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


def history_body(frame):
    """历史面板正文行：按 y 坐标归行（面板内 y ≥ 100，行高 36）。"""
    rows = {}
    for l in frame["layers"]:
        for o in l["ops"]:
            if o.get("kind") != "drawText":
                continue
            y = o.get("y")
            if y is None or y < 100:
                continue
            rows[y] = o["text"]
    return rows


def chapter_rows(frame):
    """章节回览面板的条目行（`○ 001・…` / `● …` / `▶ …` / `× 关闭`）。"""
    out = []
    for l in frame["layers"]:
        for o in l["ops"]:
            if o.get("kind") != "drawText":
                continue
            t = (o.get("text") or "").strip()
            if t[:1] in ("○", "●", "▶", "×", "○", "●", "▶") or t.startswith("×"):
                out.append(t)
    return out


def dialogue_of(frame):
    """当前对白/旁白的文本（面板行不算）。"""
    for l in frame["layers"]:
        for o in l["ops"]:
            if o.get("kind") != "drawText":
                continue
            if (o.get("y") or 0) < 8:
                continue
            t = (o.get("text") or "").strip()
            if t and t not in ("菜单", "章节回览"):
                return t
    return ""


def chapter_check(frames, tag):
    """M293：章节回览必须是**真章节名**，且当前章有 ▶ 标记。

    **逐帧判**：面板开着的那几帧里只要有一帧还留着 `com_part_2:2` 这类
    内部 chunk 标签就红。只挑最后一帧判会漏掉「大部分帧都对、个别帧错」
    的形态（本轮反例就是这么漏的）。
    """
    # 「菜单里有一行叫章节回览」不等于「面板开着」—— 只认真的画出了
    # ○/●/▶/× 条目行的那几帧。
    hit = [k for k in sorted(frames)
           if "章节回览" in texts(frames[k]) and chapter_rows(frames[k])]
    if not hit:
        ok(False, f"章节回览面板打开（{tag}）")
        return
    allrows = [chapter_rows(frames[k]) for k in hit]
    rows = allrows[-1]
    # 面板只列**包里真有的章**：切片带 3 本就该 3 行 + 关闭行。行数下限按
    # 「至少 2 章 + 关闭」判，同时要求没有空行。
    ok(all(len(r) >= 3 for r in allrows),
       f"章节回览行数 = 章数+关闭（{len(hit)} 帧，最少 {min(len(r) for r in allrows)} 行）")
    ok(all(0 < len(r) == len([x for x in r if x]) for r in allrows),
       "章节回览无空行")
    ok(any(r[:1] == "▶" for r in rows), "章节回览标出当前章（▶）")
    ok(all(any("・" in x for x in r) for r in allrows),
       "章节回览用的是真章节名（含「・」标题）")
    bad = [x for r in allrows for x in r if "com_part" in x or "dummy" in x]
    ok(not bad, "章节回览不再列内部 chunk 标签（com_part/dummy）",
       f"{len(bad)} 行仍有（如 {bad[0][:20]}）" if bad else "")
    ok(all(any(x.startswith("×") for x in r) for r in allrows),
       "章节回览末行是「× 关闭」")


def slot_check(frames, tag):
    """M293：读档必须落在**存档那一刻那一句**上。"""
    keys = sorted(frames)
    if len(keys) <= 40:
        ok(False, f"存读档帧不足（{tag}）")
        return
    before = dialogue_of(frames[keys[24]])
    after = dialogue_of(frames[keys[40]])
    ok(bool(before) and before == after,
       f"读档落点＝存档那一句（{tag}）", f"存「{before[:16]}」/读「{after[:16]}」")
    nxt = dialogue_of(frames[keys[42]])
    ok(bool(nxt) and nxt != after, f"读档后下一次点击才前进（{tag}）")


def tap_frames(path):
    """从真跑器的 taps.log 读「哪几帧真的点过」（`== tap N ==`）。"""
    out = set()
    if not path or not os.path.exists(path):
        return out
    with open(path, encoding="utf-8", errors="replace") as fh:
        for line in fh:
            m = re.match(r"== tap (\d+) ==", line.strip())
            if m:
                out.add(int(m.group(1)))
    return out


def dialog_deltas(frames):
    """逐帧看 dialogLines 的变化：{帧号: 增量}（只留非零）。"""
    prev = None
    deltas = {}
    for k in sorted(frames):
        v = frames[k].get("dialogLines")
        if v is None:
            continue
        n = int(k[1:])
        if prev is not None and v != prev:
            deltas[n] = v - prev
        prev = v
    return deltas


def click_gate(frames, taps_path):
    """M292（附录 G 的 P1）：剧情只能被**真点击**推动。

    判据不猜脚本，直接拿真跑器写下的 taps.log 当事实来源：
      1. 每一处 dialogLines 变化，都必须落在一个真点过的帧上；
      2. 一次点击最多推一段（|增量| ≤ 4，实测一句 = 2）；
      3. 整包至少发生过 1 次推进（否则「不推进」也能空过）。
    """
    print("\n== 点击闸门（P1：不点不动）")
    taps = tap_frames(taps_path)
    if not taps:
        warn(f"没有可读的 taps.log（{taps_path or '未给'}），跳过点击闸门")
        return
    deltas = dialog_deltas(frames)
    ok(len(deltas) > 0, f"整包有剧情推进（{len(deltas)} 处）")
    stray = sorted(n for n in deltas if n not in taps)
    ok(not stray, "每次推进都发生在真点击的帧上", f"没点就动了 {stray[:8]}")
    big = {n: d for n, d in deltas.items() if abs(d) > 4}
    ok(not big, "一次点击最多推一段（|Δ| ≤ 4）", f"一次跳多段 {list(big.items())[:5]}")
    noop = sorted(n for n in taps if n not in deltas)
    print(f"  · 点过 {len(taps)} 帧，其中 {len(noop)} 帧没有推进（面板/关面板/重复点）")


def idle_freeze(frames, label):
    """无点击的连拍必须一动不动（P1 的反面）。"""
    print(f"\n== 无点击冻结（{label}）")
    ks = sorted(frames)
    vals = [(k, frames[k].get("dialogLines")) for k in ks]
    ok(all(v is not None for _, v in vals), "帧含 dialogLines 字段")
    started = [(k, v) for k, v in vals if v]
    if not started:
        ok(False, "帧集里出现过剧情（否则无从判冻结）")
        return
    first = started[0][0]
    tail = [(k, v) for k, v in vals if k >= first]
    ok(len(set(v for _, v in tail)) == 1,
       f"{first}..{ks[-1]} 无点击期间对白行号一字未动",
       f"变化 {dict(tail)}")
    last = [(k, frames[k].get("lastDialog")) for k, _ in tail]
    ok(len(set(v for _, v in last)) == 1, f"{first}..{ks[-1]} 最后一句也未被改写",
       f"{set(v for _, v in last)}")



def transition_check(frames, label):
    """M296：换场转场真的发生了、而且没把剧本掐死。

    历史故障形态不是「转场没做」，而是「转了，但转场期间剧本被杀」——进正文
    17 帧全白、`dialogLines` 恒 0（M260 的原始记录）。所以这条既要求转场真的
    发生过（带 `transReports` 的帧足够多），也要求这些帧上对白行号非 0、
    并且整本走到了尾。默认现在就是开着的；关掉转场（GALBOX_NOTRANS=1）
    这一条会红——那正是「换回硬切」的对照信号。
    """
    tr = {k: v for k, v in frames.items() if (v.get("transReports") or 0) > 0}
    ok(len(tr) >= 30, f"{label} 换场转场真的发生（{len(tr)} 帧带 transReports，门槛 30）")
    blank = sorted(k for k, v in tr.items() if not (v.get("dialogLines") or 0))
    ok(not blank, f"{label} 转场期间不是白屏（这几帧对白行号 > 0）", f"空白帧 {blank[:5]}")
    top = max([v.get("dialogLines") or 0 for v in tr.values()] or [0])
    ok(top >= 70, f"{label} 转场开着也能把整本走完（对白到 {top} 行，门槛 70）")


def images(frame):
    return sum(1 for l in frame["layers"]
               if l.get("image") or any(o.get("kind") == "drawImage" for o in l["ops"]))


def sprite_layers(frame):
    """立绘层（fgimage/…），按快照里的 seq（= 挂载/绘制顺序）排好。"""
    out = [l for l in frame["layers"]
           if ((l.get("image") or {}).get("storage") or "").startswith("fgimage/")]
    return sorted(out, key=lambda l: l.get("seq", 0))


def sprite_order(frames, label):
    """M300：立绘的叠放顺序必须是「身体 → 髪かぶせ → 表情」。

    层表（<stem>_0.txt）的行序把刘海和表情排在身体**前面**，照行序挂 =
    身体最后画，把眼睛和嘴整片盖住 —— 实拍是一张没有五官的脸。
    判据用几何特征代替看图：身体层是整张立绘（高 ≈ 窗口），刘海/表情这类
    零碎层只有几十像素，所以**最底下那层必须显著最高**（≥ 其余最高者的 2 倍）。
    一旦刘海/表情画在身体下面，屏幕上的脸就是一片没有五官的皮肤。
    """
    multi = 0
    bad = []
    for key in sorted(frames):
        fg = sprite_layers(frames[key])
        if len(fg) < 2:
            continue
        multi += 1
        hs = [l.get("height", 0) for l in fg]
        rest = max(hs[1:]) if len(hs) > 1 else 0
        if hs[0] < rest * 2:
            bad.append((key, [round(h) for h in hs]))
    if multi == 0:
        ok(False, f"{label} 有立绘的帧（至少两层）")
        return
    ok(multi >= 5, f"{label} 立绘真的分层挂上（{multi} 帧 ≥2 层，门槛 5）")
    ok(not bad, f"{label} 立绘叠放顺序是「身体→刘海→表情」（身体在最底下且显著最大）",
       f"身体被叠到上面 {bad[:3]}")

    # 顺序对了还要位置对：刘海/表情是贴在身上的补片，必须落在身体矩形里。
    # 缩放算错（canvasW/canvasH 取成 0 → sc2=1）时整张立绘会被推到屏幕外，
    # 或补片飞到头外 —— 这类回归光看顺序判不出来。
    out = []
    for key in sorted(frames):
        fg = sprite_layers(frames[key])
        if len(fg) < 2:
            continue
        b = fg[0]
        bl, bt, br, bb = b["left"], b["top"], b["left"] + b["width"], b["top"] + b["height"]
        for l in fg[1:]:
            if (l["left"] < bl - 2 or l["top"] < bt - 2
                    or l["left"] + l["width"] > br + 2
                    or l["top"] + l["height"] > bb + 2):
                out.append((key, l["image"]["storage"].split("/")[-1]))
    ok(not out, f"{label} 刘海/表情补片都落在身体矩形内",
       f"补片越界 {out[:3]}")

    # 背景必须垫在立绘下面（合成顺序的最外层约束）。
    over = []
    for key in sorted(frames):
        bgs = [l for l in frames[key]["layers"]
               if ((l.get("image") or {}).get("storage") or "").startswith("bgimage/")]
        fgs = sprite_layers(frames[key])
        if not bgs or not fgs:
            continue
        if max(l.get("seq", 0) for l in bgs) > min(l.get("seq", 0) for l in fgs):
            over.append(key)
    ok(not over, f"{label} 背景垫在立绘之下", f"立绘被背景盖住 {over[:3]}")
    # M302：站位必须落在窗口里。PSB 的负数没做符号扩展时，`xpos=-240`
    # 会变成 +65296（0xFF10 当无符号读），立绘整张飞出屏幕右侧 —— 顺序、
    # 补片、背景全对，屏幕上却一个人也没有。
    off = []
    for key in sorted(frames):
        f = frames[key]
        w = int(f["window"]["width"])
        for l in sprite_layers(f):
            if l["left"] > w or l["left"] + l["width"] < 0:
                off.append((key, l["image"]["storage"].split("/")[-1], round(l["left"])))
    ok(not off, f"{label} 立绘站位落在窗口内（|left| 不越界）", f"立绘飞出窗口 {off[:3]}")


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
    ap.add_argument("--idle", default="")
    ap.add_argument("--taps", default="")
    ap.add_argument("--chap", default="")
    ap.add_argument("--slot", default="")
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
        # M292：历史面板一屏 10 行（112px 起、行高 36）。原来的「≥12」是把
        # 面板外那条 message box 也算进去了 —— 对白在面板后面有没有画，取决于
        # 当时那句话有没有「」。改成数面板正文行（y ≥ 100），再要求其中
        # 至少 8 行是带「」的对白。
        body = history_body(frames["f059"])
        quoted = [x for x in body.values() if DIALOG_ROW.search(x)]
        ok(any(x.startswith("历史 ") for x in texts(frames["f059"])), "历史面板（含页码）")
        ok(len(body) >= 10, f"历史面板铺满（{len(body)} 行 / 一屏 10 行）")
        ok(len(quoted) >= 8, f"历史对白行 ≥ 8（{len(quoted)}）")
    if "f065" in frames:
        t = texts(frames["f065"])
        ok(sum(1 for x in t if x == "返回") == 1 and any(x == "设置" for x in t)
           and any(x.startswith("自动间隔：") for x in t) and any(x.startswith("字号：") for x in t),
           "设置三行齐全（设置 / 自动间隔 / 字号 / 返回）")

    print("\n== 立绘合成（M300：身体 → 髪かぶせ → 表情）")
    sprite_order(frames, "本目录")

    print("\n== 换场转场（M296）")
    transition_check(frames, "本目录")

    modal_check(frames, "本目录")
    click_gate(frames, args.taps)
    if args.modal:
        mframes = load_dir(args.modal)
        if not mframes:
            ok(False, f"--modal 目录为空（{args.modal}）")
        else:
            modal_check(mframes, args.modal)
    if args.idle:
        iframes = load_dir(args.idle)
        if not iframes:
            ok(False, f"--idle 目录为空（{args.idle}）")
        else:
            idle_freeze(iframes, args.idle)

    if args.chap:
        cframes = load_dir(args.chap)
        if not cframes:
            ok(False, f"--chap 目录为空（{args.chap}）")
        else:
            chapter_check(cframes, args.chap)
    if args.slot:
        sframes = load_dir(args.slot)
        if not sframes:
            ok(False, f"--slot 目录为空（{args.slot}）")
        else:
            slot_check(sframes, args.slot)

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
