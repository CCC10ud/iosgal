#!/usr/bin/env python3
"""Turn a Kirikiri PSB/SCN scene into a small, engine-friendly script.

The output keeps only what a vertical-slice player really needs:
scene labels, dialogue (JP + CN), speaker, background / character / BGM cues,
choices and jumps.  Rich animation commands stay in the `raw_lines` field so
nothing is silently lost during research.

Usage:
  python scn2script.py SCENE.scn --out out.json
  python scn2script.py SCENE.scn --play --limit 8
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from psb_scn import PSB


def language_text(variants, index: int):
    if not isinstance(variants, list) or index >= len(variants):
        return None
    v = variants[index]
    if isinstance(v, str):
        return v
    if isinstance(v, list):
        parts = [p for p in v if isinstance(p, str) and p]
        return parts[-1] if parts else None
    if isinstance(v, dict):
        # 选项语言项是 {"text": "...", "speechtext": "...", "searchtext": "..."}。
        for key in ("text", "speechtext", "searchtext"):
            val = v.get(key)
            if isinstance(val, str) and val:
                return val
    return None


def env_cues(env):
    """Extract background / character / BGM names from a saved env snapshot."""
    cues = {"bg": None, "bgm": None, "face": None, "face_options": None}
    if not isinstance(env, dict):
        return cues
    for entry in env.get("data") or []:
        if not isinstance(entry, list) or len(entry) < 3:
            continue
        name, _class, state = entry[0], entry[1], entry[2]
        if not isinstance(state, dict):
            continue
        if name == "bgm":
            replay = state.get("replay") or {}
            cues["bgm"] = replay.get("filename") or state.get("filename")
        image = (state.get("redraw") or {}).get("imageFile") or {}
        filename = image.get("file")
        if not filename:
            continue
        if name in ("stage", "stage2", "ev", "event"):
            cues["bg"] = filename
        if name in ("face", "msgwin") or "stand" in str(filename):
            cues["face"] = filename
            cues["face_options"] = image.get("options")
    return cues


def convert(path: Path) -> dict:
    psb = PSB(path.read_bytes())
    root = psb.root
    scenes = []
    for scene in root.get("scenes", []):
        steps = []
        for text in scene.get("texts") or []:
            if not isinstance(text, list):
                continue
            variants = text[2] if len(text) > 2 else None
            jp = language_text(variants, 0)
            zh = language_text(variants, 2)
            if not jp and not zh:
                continue
            step = {
                "kind": "text",
                "speaker": text[0] if len(text) > 0 else None,
                "jp": jp,
                "zh": zh,
                "voice": text[1] if len(text) > 1 and isinstance(text[1], str) else None,
            }
            step.update(env_cues(text[5] if len(text) > 5 else None))
            steps.append(step)
        # 507 的 selects 是两个选项字典直接平铺（没有外层 text 数组）；
        # 其他场景把选项包在 text 列表里。两种形态都收进同一个 select 节点。
        choices = []
        for sel in scene.get("selects") or []:
            if not isinstance(sel, dict):
                continue
            raw_choices = (sel.get("text") if isinstance(sel.get("text"), list)
                           else [sel])
            for c in raw_choices:
                if not isinstance(c, dict):
                    continue
                # 四语选项在 language 里，text 只是日文原文；只读 text 会丢中文。
                variants = c.get("language") if isinstance(c.get("language"), list) else c.get("text")
                choices.append({
                    "jp": language_text(variants, 0) or c.get("text"),
                    "zh": language_text(variants, 2) or language_text(variants, 1),
                    "target": c.get("target"),
                    "storage": c.get("storage"),
                    "exp": c.get("exp") or c.get("eval"),
                    "tag": c.get("tag"),
                })
        if choices:
            steps.append({"kind": "select", "choices": choices})
        for nxt in scene.get("nexts") or []:
            if isinstance(nxt, dict):
                steps.append({
                    "kind": "next",
                    "storage": nxt.get("storage"),
                    "target": nxt.get("target"),
                    "type": nxt.get("type"),
                    "eval": nxt.get("eval") or nxt.get("exp"),
                })
        scenes.append({
            "label": scene.get("label"),
            "firstLine": scene.get("firstLine"),
            "steps": steps,
            "raw_line_count": len(scene.get("lines") or []),
        })
    return {"name": root.get("name"), "source": str(path), "scenes": scenes}


def show(script: dict, limit: int) -> None:
    print(f"== {script['name']} ==")
    shown = 0
    for scene in script["scenes"]:
        print(f"-- {scene['label']} ({len(scene['steps'])} steps, {scene['raw_line_count']} raw lines)")
        for step in scene["steps"]:
            if step["kind"] == "text":
                name = step.get("speaker") or ""
                jp = step.get("jp") or ""
                zh = step.get("zh") or ""
                cues = []
                for key in ("bg", "face", "bgm"):
                    if step.get(key):
                        cues.append(f"{key}={step[key]}")
                print(f"  [{name}] {jp}")
                if zh and zh != jp:
                    print(f"      中文: {zh}")
                if cues:
                    print("      " + " ".join(cues))
            elif step["kind"] == "select":
                for c in step["choices"]:
                    print(f"  ? {c.get('zh') or c.get('jp')} -> {c.get('storage')} {c.get('target')}")
            else:
                print(f"  -> {step.get('storage')} {step.get('target')} type={step.get('type')} eval={step.get('eval')}")
            shown += 1
            if shown >= limit:
                return


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("file")
    ap.add_argument("--out")
    ap.add_argument("--play", action="store_true")
    ap.add_argument("--limit", type=int, default=12)
    args = ap.parse_args()

    script = convert(Path(args.file))
    if args.out:
        Path(args.out).write_text(json.dumps(script, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"wrote {args.out}: {sum(len(s['steps']) for s in script['scenes'])} steps")
    if args.play or not args.out:
        show(script, args.limit)


if __name__ == "__main__":
    main()
