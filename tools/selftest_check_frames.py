#!/usr/bin/env python3
"""selftest_check_frames.py — 给判据脚本本身造反例（附录 E 的可执行版）。

正向全绿不能证明判据有效；必须证明「把数据改坏，它真的会红」。

用法：
    python3 tools/selftest_check_frames.py <frames 目录> [--modal <多帧目录>]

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
    args = ap.parse_args()
    modal = args.modal or args.frames

    cases = []

    def case(name, mutate, expect):
        cases.append((name, mutate, expect))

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
        for n in list(range(38, 48)) + list(range(50, 60)) + list(range(60, 72)):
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

    case("删「槽 3（空）」一行", m_slot3, "槽 1 / 2 / 3")
    case("删 4 行历史对白", m_hist, "历史对白行")
    case("删「设置」标题行", m_set, "设置三行")
    case("删菜单「存档」一行", m_menu, "菜单十行")
    case("改写面板期屏上对白", m_dialog, "屏上对白行未被改写")

    code0, out0 = run([args.frames] + (["--modal", modal] if args.modal else []))
    ok_all = code0 == 0 and "0 FAIL" in out0
    print(("PASS" if ok_all else "FAIL") + "  正向：原包应全绿")
    P, F = (1, 0) if ok_all else (0, 1)

    for name, mutate, expect in cases:
        tmp = tempfile.mkdtemp(prefix="gbneg-")
        try:
            dst = os.path.join(tmp, "frames")
            shutil.copytree(args.frames, dst)
            mutate(dst)
            if os.path.abspath(modal) == os.path.abspath(args.frames):
                mdir = dst
            else:
                mdir = os.path.join(tmp, "modal")
                shutil.copytree(modal, mdir)
                mutate(mdir)
            code, out = run([dst] + (["--modal", mdir] if args.modal else []))
            good = code != 0 and expect in out
            print(("PASS" if good else "FAIL") + f"  反向：{name}（期望报「{expect}」）")
            P, F = (P + 1, F) if good else (P, F + 1)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    print(f"\n合计 {P} PASS / {F} FAIL")
    return 0 if F == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
