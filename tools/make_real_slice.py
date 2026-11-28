#!/usr/bin/env python3
"""Build a small, *real asset* XP3 slice that the iOS player can run.

Input : a decompiled SCN (psb_scn.py + scn2script.py) and a PNG decoded from
        the game's own WebP background.
Output: dist/fixtures/real-slice.xp3 with scenario/first.ks + bg image.

The script is intentionally a KagEngine subset (bg + say + wait + end) so the
existing C++ engine can execute it without TJS2 macros.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))

from scn2script import convert  # noqa: E402
from xp3_fixture import build_xp3, parse_xp3  # noqa: E402


def text_line(step: dict) -> str | None:
    text = (step.get("zh") or step.get("jp") or "").replace("\n", "")
    if not text:
        return None
    speaker = step.get("speaker")
    return (f"【{speaker}】" if speaker else "") + text + "[l]"


def make_ks(script: dict, limit: int) -> str:
    lines = ["*start", "[bg storage=\"bg/sora.png\"]"]
    count = 0
    for scene in script["scenes"]:
        for step in scene["steps"]:
            if step["kind"] != "text":
                continue
            line = text_line(step)
            if not line:
                continue
            lines.append(line)
            count += 1
            if count >= limit:
                lines.append("[s]")
                return "\n".join(lines) + "\n"
    lines.append("[s]")
    return "\n".join(lines) + "\n"


def make_branch_ks(script: dict, limit: int) -> str:
    """真实选项场景（507・サブ－選択肢）→ KagEngine 可执行的 [select] 脚本。

    选项文本、目标标签和两条分支的对白都来自 SCN，不手写假选项。
    """
    select_scene = next((s for s in script["scenes"]
                         if any(st["kind"] == "select" for st in s["steps"])), None)
    if select_scene is None:
        raise SystemExit("这个 SCN 里没有 select，不能生成分支切片")
    choice = next(st for st in select_scene["steps"] if st["kind"] == "select")
    lines = ["*start", "[bg storage=\"bg/sora.png\"]"]

    # 选项前的几句铺垫，取第一个有对白的场景。
    prelude = next((s for s in script["scenes"]
                    if any(st["kind"] == "text" for st in s["steps"])), None)
    if prelude:
        for step in prelude["steps"][:3]:
            if step["kind"] == "text":
                line = text_line(step)
                if line:
                    lines.append(line)

    lines.append("[select]")
    targets = []
    for c in choice["choices"]:
        label = (c.get("zh") or c.get("jp") or "").replace("|", "／")
        target = (c.get("target") or "").lstrip("*")
        if not label or not target:
            continue
        # KagEngine 的 [select] 选项形态就是 [*文案|*标签]。
        lines.append(f"[*{label}|*{target}]")
        targets.append(target)
    lines.append("[endselect]")
    if len(targets) < 2:
        raise SystemExit("真实选项不足两条，分支链没有意义")

    by_label = {s.get("label", "").lstrip("*"): s for s in script["scenes"]}
    for target in targets:
        scene = by_label.get(target)
        lines.append(f"*{target}")
        if scene:
            shown = 0
            for step in scene["steps"]:
                if step["kind"] != "text":
                    continue
                line = text_line(step)
                if not line:
                    continue
                lines.append(line)
                shown += 1
                if shown >= limit:
                    break
        lines.append("[jump target=*after]")
    lines.append("*after")
    lines.append("[s]")
    return "\n".join(lines) + "\n"


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--scn", default=None)
    ap.add_argument("--bg", default=str(ROOT / "_survey" / "sora.png"))
    ap.add_argument("--out", default=None)
    ap.add_argument("--limit", type=int, default=10)
    ap.add_argument("--branch", action="store_true",
                    help="生成带真实 [select] 选项与两条分支的切片")
    args = ap.parse_args()

    scn = args.scn or str(ROOT / "_survey" /
                          ("scene507.scn" if args.branch else "scene114.scn"))
    out_path = Path(args.out or (ROOT / "dist" /
                    ("real-slice-branch.xp3" if args.branch else "real-slice.xp3")))
    script = convert(Path(scn))
    ks = (make_branch_ks(script, min(args.limit, 4)) if args.branch
          else make_ks(script, args.limit))
    entries = [
        {"name": "startup.tjs", "data": ("// real-game slice generated from " +
                                         Path(scn).name + "\n").encode("ascii")},
        {"name": "scenario/first.ks", "data": ks.encode("utf-8")},
        {"name": "bg/sora.png", "data": Path(args.bg).read_bytes(), "parts": [True]},
    ]
    blob = build_xp3(entries, index_compressed=True, mz_prefix=False)
    parsed = parse_xp3(blob, collect_data=True)
    names = [e["name"] for e in parsed["entries"]]
    if set(names) != {e["name"] for e in entries}:
        raise SystemExit(f"pack round-trip mismatch: {names}")
    if files_readback := {e["name"]: e["data"] for e in parsed["entries"]}:
        if files_readback["scenario/first.ks"] != ks.encode("utf-8"):
            raise SystemExit("readback mismatch: scenario/first.ks")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(blob)
    print(f"wrote {out_path} ({len(blob)} bytes, {len(names)} files)")
    print("--- scenario/first.ks ---")
    print(ks)
    meta = {
        "source_scn": scn,
        "game_scene": script["name"],
        "files": {e["name"]: e["orgSize"] for e in parsed["entries"]},
        "limit": args.limit,
        "branch": args.branch,
    }
    out_path.with_suffix(".json").write_text(json.dumps(meta, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
