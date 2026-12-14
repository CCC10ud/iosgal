#!/usr/bin/env python3
"""selftest_check_frames.py — 给判据脚本本身造反例（附录 E 的可执行版）。

正向全绿不能证明判据有效；必须证明「把数据改坏，它真的会红」。

用法：
    python3 tools/selftest_check_frames.py <frames 目录> \
        [--modal <多帧目录>] [--idle <无点击连拍目录>] [--taps <taps.log>]

每条反例都在临时副本上做，不动原包。输出 PASS / FAIL，退出码 0 表示
「该红的都红了、该绿的还是绿」。
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.join(HERE, "check_frames.py")


def run(args):
    p = subprocess.run([sys.executable, CHECK] + args, capture_output=True, text=True)
    return p.returncode, p.stdout


def load(p):
    with open(p, encoding="utf-8") as fh:
        return json.load(fh)


def dump(d, p):
    with open(p, "w", encoding="utf-8") as fh:
        json.dump(d, fh, ensure_ascii=False)


def strip_texts(d, pred):
    for l in d["layers"]:
        l["ops"] = [o for o in l["ops"] if not (o.get("kind") == "drawText" and pred(o.get("text", "")))]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames")
    ap.add_argument("--modal", default="")
    ap.add_argument("--idle", default="")
    ap.add_argument("--taps", default="")
    ap.add_argument("--chap", default="")
    ap.add_argument("--slot", default="")
    args = ap.parse_args()
    modal = args.modal or args.frames

    base = [args.frames]
    if args.modal:
        base += ["--modal", modal]
    if args.idle:
        base += ["--idle", args.idle]
    if args.taps:
        base += ["--taps", args.taps]

    cases = []

    def case(name, mutate, expect, taps_mutate=None):
        cases.append((name, mutate, expect, taps_mutate))

    def m_slot3(tmp):
        p = os.path.join(tmp, "f053.json")
        d = load(p)
        strip_texts(d, lambda t: t.startswith("槽 3"))
        dump(d, p)

    def m_hist(tmp):
        p = os.path.join(tmp, "f059.json")
        d = load(p)
        n = [0]

        def pred(t):
            if "「" in t and "」" in t and n[0] < 4:
                n[0] += 1
                return True
            return False
        strip_texts(d, pred)
        dump(d, p)

    def m_set(tmp):
        p = os.path.join(tmp, "f065.json")
        d = load(p)
        strip_texts(d, lambda t: t == "设置")
        dump(d, p)

    def m_menu(tmp):
        p = os.path.join(tmp, "f041.json")
        d = load(p)
        strip_texts(d, lambda t: t == "存档")
        dump(d, p)

    def m_dialog(tmp):
        # 面板开着的那一帧，把屏上对白改掉（字段不动）——最刁的一种造假
        for n in list(range(38, 48)) + list(range(50, 72)):
            p = os.path.join(tmp, f"f{n:03d}.json")
            if not os.path.exists(p):
                continue
            d = load(p)
            for l in d["layers"]:
                for o in l["ops"]:
                    if o.get("kind") == "drawText" and "「" in o.get("text", "") and "」" in o.get("text", ""):
                        o["text"] = "「【对白被改写】」"
                        dump(d, p)
                        return
        raise SystemExit("找不到带对白的面板帧，反例构造失败")

    def m_idle(tmp):
        # 无点击连拍里，把中间一帧的对白行号偷偷推一句（P1 复发的最典型形态）
        p = os.path.join(tmp, "f010.json")
        if not os.path.exists(p):
            raise SystemExit("idle 帧集里没有 f010")
        d = load(p)
        d["dialogLines"] = int(d.get("dialogLines") or 0) + 2
        dump(d, p)

    def m_stray(tmp):
        # 主集里挑一个**没点过**的帧，把剧情偷偷往前推（「不点也动」）
        for n in (1, 2):
            p = os.path.join(tmp, f"f{n:03d}.json")
            if os.path.exists(p):
                d = load(p)
                d["dialogLines"] = 40
                dump(d, p)
                return
        raise SystemExit("主集里没有 f001/f002")

    def m_chap_title(tmp):
        # 把真章节名换成内部 chunk 标签：这正是复验方报的那个现象
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            hit = False
            for l in d["layers"]:
                for o in l["ops"]:
                    t = o.get("text", "")
                    if o.get("kind") == "drawText" and "・" in t and t[:1] in ("○", "●", "▶"):
                        o["text"] = "▶ com_part_2:2" if t[:1] == "▶" else "○ dummy1"
                        hit = True
            if hit:
                dump(d, p)
                return
        raise SystemExit("找不到章节回览帧，反例构造失败")

    def m_slot_line(tmp):
        # 读档后那一帧把对白换掉 —— 「落点差一句」的最直接造假
        p = os.path.join(tmp, "f040.json")
        if not os.path.exists(p):
            raise SystemExit("slot 帧集里没有 f040")
        d = load(p)
        done = False
        for l in d["layers"]:
            for o in l["ops"]:
                if (o.get("kind") == "drawText" and (o.get("y") or 0) >= 8
                        and o.get("text") and o["text"] != "菜单"):
                    o["text"] = "【读档落点被改】"
                    done = True
        if not done:
            raise SystemExit("f040 里没有对白行")
        dump(d, p)

    def taps_drop_one(path):
        # 把「点过第 20 帧」这条记录删掉：帧数据没动，但点击与推进对不上了
        if not path or not os.path.exists(path):
            raise SystemExit("没有 taps.log，反例构造失败")
        out, dropped = [], False
        with open(path, encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if not dropped and line.strip() == "== tap 20 ==":
                    dropped = True
                    continue
                out.append(line)
        if not dropped:
            raise SystemExit("taps.log 里没有 tap 20，反例构造失败")
        with open(path, "w", encoding="utf-8") as fh:
            fh.writelines(out)

    def m_notrans(tmp):
        # 把每帧的 transReports 清零 = 偷偷退回硬切（转场根本没发生）
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            d["transReports"] = 0
            dump(d, p)

    def m_trans_blank(tmp):
        # 转场那一帧把画面对白抹成 0 = M260 的老故障形态（转了但剧本被杀）
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            if (d.get("transReports") or 0) > 0:
                d["dialogLines"] = 0
                d["lastDialog"] = ""
                dump(d, p)
                return
        raise SystemExit("帧集里没有带 transReports 的帧，反例构造失败")

    def m_sprite_order(tmp):
        # 把立绘层序退回层表行序 = 身体最后画、把五官盖掉（M300 修的就是这个）
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            fg = [l for l in d["layers"]
                  if ((l.get("image") or {}).get("storage") or "").startswith("fgimage/")]
            if len(fg) < 2:
                continue
            fg.sort(key=lambda l: l.get("seq", 0))
            top = max(l.get("seq", 0) for l in fg)
            fg[0]["seq"] = top + 1          # 身体挪到最后画
            dump(d, p)
            return
        raise SystemExit("帧集里没有分层立绘，反例构造失败")

    def m_sprite_offset(tmp):
        # 缩放算错：表情补片被推到身体外（验「补片越界」这条）
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            fg = [l for l in d["layers"]
                  if ((l.get("image") or {}).get("storage") or "").startswith("fgimage/")]
            if len(fg) < 2:
                continue
            fg.sort(key=lambda l: l.get("seq", 0))
            fg[-1]["left"] = fg[0]["left"] + fg[0]["width"] + 40
            dump(d, p)
            return
        raise SystemExit("帧集里没有分层立绘，反例构造失败")

    case("立绘层序退回层表行序（身体压住五官）", m_sprite_order, "立绘叠放顺序")
    def m_bg_over(tmp):
        # 背景被画到立绘上面（合成顺序反了）
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            bgs = [l for l in d["layers"]
                   if ((l.get("image") or {}).get("storage") or "").startswith("bgimage/")]
            fgs = [l for l in d["layers"]
                   if ((l.get("image") or {}).get("storage") or "").startswith("fgimage/")]
            if not bgs or not fgs:
                continue
            top = max(l.get("seq", 0) for l in d["layers"])
            bgs[0]["seq"] = top + 1
            dump(d, p)
            return
        raise SystemExit("帧集里没有「背景 + 立绘」同框，反例构造失败")

    def m_sprite_fly(tmp):
        # M302 反例：负数没做符号扩展 → xpos=-240 变 +65296，立绘飞出屏幕
        for nm in sorted(os.listdir(tmp)):
            p = os.path.join(tmp, nm)
            d = load(p)
            fg = [l for l in d["layers"]
                  if ((l.get("image") or {}).get("storage") or "").startswith("fgimage/")]
            if not fg:
                continue
            fg.sort(key=lambda l: l.get("seq", 0))
            fg[0]["left"] = 65296.0
            dump(d, p)
            return
        raise SystemExit("帧集里没有立绘，反例构造失败")

    case("表情补片被推离身体（缩放算错）", m_sprite_offset, "补片都落在身体矩形内")
    case("立绘站位变成 +65296（负数没符号扩展）", m_sprite_fly, "立绘站位落在窗口内")
    case("背景被画到立绘上面", m_bg_over, "背景垫在立绘之下")

    case("删「槽 3（空）」一行", m_slot3, "槽 1 / 2 / 3")
    case("删 4 行历史对白", m_hist, "历史对白行")
    case("删「设置」标题行", m_set, "设置三行")
    case("删菜单「存档」一行", m_menu, "菜单十行")
    case("把转场退回硬切（transReports 清零）", m_notrans, "换场转场真的发生")
    case("转场期间画面被抹空", m_trans_blank, "转场期间不是白屏")
    case("改写面板期屏上对白", m_dialog, "屏上对白行未被改写")
    if args.idle:
        case("无点击连拍里偷推一句", m_idle, "无点击期间对白行号一字未动")
    if args.chap:
        case("章节回览换成内部 chunk 标签", m_chap_title, "不再列内部 chunk")
    if args.slot:
        case("读档落点偷换一句", m_slot_line, "读档落点")
    if args.taps:
        case("没点过的帧偷推剧情", m_stray, "没点就动了")
        case("删掉一条点击记录", lambda tmp: None, "没点就动了", taps_drop_one)

    code0, out0 = run(base)
    ok_all = code0 == 0 and "0 FAIL" in out0
    print(("PASS" if ok_all else "FAIL") + "  正向：原包应全绿")
    P, F = (1, 0) if ok_all else (0, 1)

    for name, mutate, expect, taps_mutate in cases:
        tmp = tempfile.mkdtemp(prefix="gbneg-")
        try:
            dst = os.path.join(tmp, "frames")
            shutil.copytree(args.frames, dst)
            # 章节/存读档这两条反例只作用在各自那份帧集上，主集保持原样。
            if mutate not in (m_chap_title, m_slot_line):
                mutate(dst)
            extra = []
            if args.modal:
                if os.path.abspath(modal) == os.path.abspath(args.frames):
                    extra += ["--modal", dst]
                else:
                    mdir = os.path.join(tmp, "modal")
                    shutil.copytree(modal, mdir)
                    if mutate not in (m_chap_title, m_slot_line):
                        mutate(mdir)
                    extra += ["--modal", mdir]
            if args.idle:
                idir = os.path.join(tmp, "idle")
                shutil.copytree(args.idle, idir)
                if mutate is m_idle:
                    mutate(idir)
                extra += ["--idle", idir]
            if args.chap:
                cdir = os.path.join(tmp, "chap")
                shutil.copytree(args.chap, cdir)
                if mutate is m_chap_title:
                    mutate(cdir)
                extra += ["--chap", cdir]
            if args.slot:
                sdir = os.path.join(tmp, "slot")
                shutil.copytree(args.slot, sdir)
                if mutate is m_slot_line:
                    mutate(sdir)
                extra += ["--slot", sdir]
            if args.taps:
                tpath = os.path.join(tmp, "taps.log")
                shutil.copyfile(args.taps, tpath)
                if taps_mutate:
                    taps_mutate(tpath)
                extra += ["--taps", tpath]
            code, out = run([dst] + extra)
            good = code != 0 and expect in out
            print(("PASS" if good else "FAIL") + f"  反向：{name}（期望报「{expect}」）")
            P, F = (P + 1, F) if good else (P, F + 1)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    print(f"\n合计 {P} PASS / {F} FAIL")
    return 0 if F == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
