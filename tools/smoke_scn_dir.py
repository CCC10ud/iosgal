#!/usr/bin/env python3
"""逐本跑 .scn 冒烟：解析 → 翻译 → 走一遍 KagRuntime，汇总成败。

用法：
    python3 tools/smoke_scn_dir.py <scn 目录> --cli <engine_cli 路径>
    python3 tools/smoke_scn_dir.py <scn 目录> --cli ... --json out.json

为什么要它：夹具里只能放几本剧本，真实游戏有近百本。任何一本的结构
（选项/条件跳转/多场景）和夹具不同，播放链路就可能在那一本上断。
这个脚本给的是「全量静态覆盖」的证据：解析成功率、对白总数、选项数。
它不替代真跑（KAG 侧的分段/上屏另有判据），但能把「哪一本解析不了」
在几秒内点出来。

注：`scenelist.scn` / `charvoice.scn` / `classlist.scn` 是**目录表**，
不是剧本（没有 scenes 数组），它们失败是预期的，报告里单列。
"""
import argparse
import glob
import json
import os
import subprocess
import sys

# 这些文件是索引表，不是剧本。
CATALOGUE = {"scenelist.scn", "charvoice.scn", "classlist.scn"}
MIN_BYTES = 20000


def run_one(cli, path, lang):
    try:
        p = subprocess.run([cli, "--scn", path, str(lang)],
                           capture_output=True, text=True, timeout=300)
    except subprocess.TimeoutExpired:
        return {"status": "timeout", "error": "engine_cli timed out"}
    out = p.stdout.strip()
    if not out:
        return {"status": "empty", "error": (p.stderr or "")[:200]}
    try:
        j = json.loads(out)
    except Exception as e:  # noqa: BLE001
        return {"status": "badjson", "error": str(e)[:120]}
    if not j.get("ok"):
        return {"status": "fail", "error": str(j.get("error", ""))[:200]}
    return {"status": "ok", "texts": j.get("texts", 0), "nodes": j.get("nodes", 0),
            "scenes": j.get("scenes", 0), "choices": j.get("choices", 0),
            "labels": j.get("labels", 0)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--cli", default="", help="engine_cli 可执行文件；不给则现场编译")
    ap.add_argument("--lang", type=int, default=2, help="语言下标（中文版=2）")
    ap.add_argument("--json", default="", help="把明细写到这个 JSON")
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()

    cli = a.cli
    if not cli:
        # 用现成的 verify_native 编译链（同一份源码列表、同一个 zlib 处理），
        # 免得这里再抄一套编译参数在 CI 上和本地悄悄漂移。
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import tempfile

        import verify_native

        cc = verify_native.compiler()
        if not cc:
            print("SKIP: 本机没有可用的 C++ 编译器，无法现场编 engine_cli。")
            return 3
        cli = verify_native.build(cc, tempfile.mkdtemp(prefix="scnsmoke_"))
        if not cli:
            print("FAIL: engine_cli 编译失败")
            return 3
        print("engine_cli -> " + cli)

    files = sorted(glob.glob(os.path.join(a.dir, "*.scn")))
    rows = []
    for f in files:
        base = os.path.basename(f)
        if os.path.getsize(f) < MIN_BYTES:
            continue
        r = run_one(cli, f, a.lang)
        r["file"] = base
        r["bytes"] = os.path.getsize(f)
        if base in CATALOGUE:
            r["catalogue"] = True
        rows.append(r)
        if not a.quiet:
            print("%-8s %8d  %s%s" % (r["status"], r["bytes"], base,
                                      ("  <- " + r["error"]) if r.get("error") else ""))

    stories = [r for r in rows if not r.get("catalogue")]
    ok = [r for r in stories if r["status"] == "ok"]
    print("\n剧本 %d 本（另有目录表 %d 个已排除）：解析成功 %d，失败 %d"
          % (len(stories), len(rows) - len(stories), len(ok), len(stories) - len(ok)))
    print("对白 %d 句 / 节点 %d / 选项 %d / 场景 %d"
          % (sum(r.get("texts", 0) for r in ok),
             sum(r.get("nodes", 0) for r in ok),
             sum(r.get("choices", 0) for r in ok),
             sum(r.get("scenes", 0) for r in ok)))
    with_choices = [r for r in ok if r.get("choices", 0) > 0]
    if with_choices:
        print("带选项的剧本 %d 本：" % len(with_choices))
        for r in with_choices:
            print("  %-42s choices=%d" % (r["file"], r["choices"]))
    bad = [r for r in stories if r["status"] != "ok"]
    for r in bad:
        print("  FAIL %s: %s" % (r["file"], r.get("error", "")))

    if a.json:
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(rows, f, ensure_ascii=False, indent=1)
        print("明细 -> " + a.json)
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
