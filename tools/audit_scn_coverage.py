#!/usr/bin/env python3
"""Audit what the game's compiled scenarios (.scn) actually ask the engine to do.

A compiled scenario stores device *state objects* everywhere - both in the
per-line environment snapshot (text[5]) and inside `envupdate` command payloads.
Each one looks like

    {"name": "stage", "class": "stage",
     "redraw": {"disp": 2, "imageFile": {"file": "空_青空"}},
     "action": [["zpos", 233.3], ["visvalue", [{"handler": "MoveAction", "time": 300, "value": 100}], 1]],
     "trans":  {"method": "crossfade", "time": 1000, "sync": 1}}

  * `redraw.imageFile.file` -> the picture this device shows
  * `replay.filename`       -> the clip this device plays (bgm / se / lse ...)
  * `action`                -> keyframe tracks; dicts with `handler`+`time` are real animation
  * `trans`                 -> the transition (crossfade / wipe ...) used when it appears

This script walks every `scn\\*.scn` of a real package and counts these, so
"what are we missing" becomes a number instead of an opinion.

Usage:
  python audit_scn_coverage.py <data.xp3> --json OUT.json --md OUT.md
"""
from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import xp3_cxdec as X            # noqa: E402
from psb_scn import PSB          # noqa: E402

# Devices native/Engine/ScnEngine.cpp actually reads out of the snapshot.
CONSUMED = {"bgm", "stage", "stage2", "ev", "event", "face", "msgwin"}


def new_stats():
    return {
        "files": 0,
        "files_failed": [],
        "scenes": 0,
        "scenes_with_text": 0,
        "scenes_with_select": 0,
        "texts": 0,
        "selects": 0,
        "voices": 0,
        "states": collections.Counter(),        # device name -> state objects
        "states_picture": collections.Counter(),
        "states_clip": collections.Counter(),
        "states_animated": collections.Counter(),   # has handler-based animation
        "states_trans": collections.Counter(),
        "trans_methods": collections.Counter(),
        "trans_times": collections.Counter(),
        "handlers": collections.Counter(),
        "tracks": collections.Counter(),
        "clip_devices": collections.Counter(),
        "clip_unique": {},                      # device -> set of filenames
        "clip_triggers": collections.Counter(),  # device -> starts along the script
        "se_line_triggers": 0,
        "se_unique": set(),
        "lines_need": collections.Counter(),
        "lines_total_env": 0,
        "image_ext": collections.Counter(),
        "image_roots": collections.Counter(),
    }


def is_animated(action):
    """True when a track carries a handler with a non-zero time."""
    if not isinstance(action, list):
        return False
    for track in action:
        stack = [track]
        while stack:
            v = stack.pop()
            if isinstance(v, dict):
                if v.get("handler") and isinstance(v.get("time"), (int, float)) and v["time"] > 0:
                    return True
                stack.extend(v.values())
            elif isinstance(v, list):
                stack.extend(v)
    return False


def audit(payloads):
    s = new_stats()
    for name, raw in payloads:
        try:
            psb = PSB(raw)
        except Exception as e:                     # noqa: BLE001
            s["files_failed"].append([name, str(e)])
            continue
        s["files"] += 1
        root = psb.root
        if not isinstance(root, dict):
            continue
        scenes = root.get("scenes")
        if not isinstance(scenes, list):
            continue

        for scene in scenes:
            if not isinstance(scene, dict):
                continue
            texts = scene.get("texts")
            selects = scene.get("selects")
            has_text = isinstance(texts, list) and texts
            has_sel = isinstance(selects, list) and selects
            if not has_text and not has_sel:
                continue
            s["scenes"] += 1
            if has_sel:
                s["scenes_with_select"] += 1
                s["selects"] += len(selects)

            # --- device state objects anywhere in the scene -------------------
            def walk(value, depth=0):
                if depth > 30:
                    return
                if isinstance(value, dict):
                    dev = value.get("name")
                    if isinstance(dev, str) and any(
                            k in value for k in ("redraw", "replay", "action", "trans")):
                        s["states"][dev] += 1
                        redraw = value.get("redraw")
                        if isinstance(redraw, dict):
                            img = redraw.get("imageFile")
                            if isinstance(img, dict) and isinstance(img.get("file"), str):
                                s["states_picture"][dev] += 1
                                f = img["file"]
                                parts = re.split(r"[\\/]", f)
                                if len(parts) > 1:
                                    s["image_roots"][parts[0]] += 1
                                m = re.search(r"\.([a-z0-9]+)$", f.lower())
                                if m:
                                    s["image_ext"][m.group(1)] += 1
                        replay = value.get("replay")
                        if isinstance(replay, dict) and isinstance(replay.get("filename"), str):
                            s["states_clip"][dev] += 1
                            s["clip_devices"][dev] += 1
                            s["clip_unique"].setdefault(dev, set()).add(replay["filename"])
                        action = value.get("action")
                        if isinstance(action, list) and action:
                            if is_animated(action):
                                s["states_animated"][dev] += 1
                            for track in action:
                                if isinstance(track, list) and track and isinstance(track[0], str):
                                    s["tracks"][track[0]] += 1
                                    stack = [track]
                                    while stack:
                                        v = stack.pop()
                                        if isinstance(v, dict):
                                            if v.get("handler"):
                                                s["handlers"][v["handler"]] += 1
                                            stack.extend(v.values())
                                        elif isinstance(v, list):
                                            stack.extend(v)
                        trans = value.get("trans")
                        if isinstance(trans, dict):
                            method = trans.get("method")
                            if isinstance(method, str) and method:
                                s["states_trans"][dev] += 1
                                s["trans_methods"][method] += 1
                                t = trans.get("time")
                                if isinstance(t, (int, float)):
                                    s["trans_times"][int(t)] += 1
                    for v in value.values():
                        walk(v, depth + 1)
                elif isinstance(value, list):
                    for v in value:
                        walk(v, depth + 1)

            walk(scene)

            # One-shot sound effects live in the command rows, not in the
            # snapshot (a "se" snapshot entry carries only its name).
            def walk_lines(value, depth=0):
                if depth > 30:
                    return
                if isinstance(value, dict):
                    if value.get("name") in ("se", "se2"):
                        rp = value.get("replay")
                        if isinstance(rp, dict) and isinstance(rp.get("filename"), str):
                            s["se_line_triggers"] += 1
                            s["se_unique"].add(rp["filename"])
                    for v in value.values():
                        walk_lines(v, depth + 1)
                elif isinstance(value, list):
                    for v in value:
                        walk_lines(v, depth + 1)

            if isinstance(scene.get("lines"), list):
                walk_lines(scene["lines"])

            # --- per-line snapshot: what the player must see on that line ----
            if not has_text:
                continue
            s["scenes_with_text"] += 1
            s["texts"] += len(texts)
            prev_clip = {}
            for t in texts:
                if not isinstance(t, list):
                    continue
                if len(t) > 3 and isinstance(t[3], list) and t[3]:
                    v = t[3][0]
                    if isinstance(v, dict) and v.get("voice"):
                        s["voices"] += 1
                env = t[5] if len(t) > 5 else None
                if not isinstance(env, dict):
                    continue
                data = env.get("data")
                if not isinstance(data, list) or not data:
                    continue
                s["lines_total_env"] += 1
                need = set()
                for entry in data:
                    if not (isinstance(entry, list) and len(entry) >= 3):
                        continue
                    dev, state = entry[0], entry[2]
                    if not isinstance(dev, str) or not isinstance(state, dict):
                        continue
                    redraw = state.get("redraw")
                    if isinstance(redraw, dict):
                        img = redraw.get("imageFile")
                        if isinstance(img, dict) and isinstance(img.get("file"), str):
                            need.add("picture")
                    replay = state.get("replay")
                    if isinstance(replay, dict) and isinstance(replay.get("filename"), str):
                        need.add("clip")
                        # A clip that differs from the previous line of this
                        # scene is an actual *start* the game asked for.
                        if prev_clip.get(dev) != replay["filename"]:
                            s["clip_triggers"][dev] += 1
                            prev_clip[dev] = replay["filename"]
                    elif isinstance(replay, dict) and replay.get("filename") is None:
                        if prev_clip.get(dev):
                            prev_clip[dev] = None
                    if is_animated(state.get("action")):
                        need.add("animation")
                    trans = state.get("trans")
                    if isinstance(trans, dict) and isinstance(trans.get("method"), str) and trans["method"]:
                        need.add("transition")
                for k in need:
                    s["lines_need"][k] += 1

    for key in ("states", "states_picture", "states_clip", "states_animated",
                "states_trans", "trans_methods", "trans_times", "handlers", "tracks",
                "clip_devices", "clip_triggers", "lines_need", "image_ext", "image_roots"):
        s[key] = s[key].most_common()
    s["clip_unique"] = {k: sorted(v) for k, v in s["clip_unique"].items()}
    s["se_unique"] = sorted(s["se_unique"])
    return s


def pct(a, b):
    return f"{100.0 * a / b:.1f}%" if b else "-"


def render_md(s):
    total = s["texts"]
    out = ["# 《千恋＊万花》剧本覆盖审计\n"]
    out.append("> 由 `tools/audit_scn_coverage.py` 对真实 `open\\data.xp3` 全量生成，可复跑。\n")
    out.append(f"- `.scn`：**{s['files']}**（解析失败 {len(s['files_failed'])}）")
    out.append(f"- 有效场景：**{s['scenes']}**（对白 {s['scenes_with_text']} / 选项 {s['scenes_with_select']}）")
    out.append(f"- 对白行：**{total}**，带语音：**{s['voices']}**（{pct(s['voices'], total)}）")
    out.append(f"- 选项：**{s['selects']}**；带环境快照的对白行：**{s['lines_total_env']}**\n")

    out.append("## 一、每行对白需要的能力\n")
    out.append("| 能力 | 需要的对白行 | 占比 | 我们做吗 |")
    out.append("|---|---|---|---|")
    need = dict(s["lines_need"])
    rows = [("picture", "换图（`redraw.imageFile`）", "✅"),
            ("clip", "播放音频（`replay.filename`）", "✅（bgm/voice）/ ❌（se）"),
            ("animation", "关键帧动画（handler + time）", "❌"),
            ("transition", "转场（`trans.method`）", "❌")]
    for key, label, did in rows:
        v = need.get(key, 0)
        out.append(f"| {label} | {v:,} | {pct(v, total)} | {did} |")
    out.append("")

    out.append("## 二、设备（device）状态对象\n")
    out.append("| 设备 | 状态对象 | 带图 | 带音频 | 真动画 | 带转场 | 我们读？ |")
    out.append("|---|---|---|---|---|---|---|")
    pics, clips, anim, trans = (dict(s["states_picture"]), dict(s["states_clip"]),
                                dict(s["states_animated"]), dict(s["states_trans"]))
    for dev, n in s["states"]:
        out.append(f"| `{dev}` | {n:,} | {pics.get(dev,0):,} | {clips.get(dev,0):,} | "
                   f"{anim.get(dev,0):,} | {trans.get(dev,0):,} | {'✅' if dev in CONSUMED else '❌'} |")
    out.append("")

    out.append("## 三、转场\n")
    out.append("| method | 次数 |")
    out.append("|---|---|")
    for k, v in s["trans_methods"][:12]:
        out.append(f"| `{k}` | {v:,} |")
    out.append("")
    out.append("| time (ms) | 次数 |")
    out.append("|---|---|")
    for k, v in s["trans_times"][:12]:
        out.append(f"| {k} | {v:,} |")
    out.append("")

    out.append("## 四、动画 handler 与轨道\n")
    out.append("| handler | 次数 |")
    out.append("|---|---|")
    for k, v in s["handlers"][:12]:
        out.append(f"| `{k}` | {v:,} |")
    out.append("")
    out.append("| 轨道 | 次数 |")
    out.append("|---|---|")
    for k, v in s["tracks"][:14]:
        out.append(f"| `{k}` | {v:,} |")
    out.append("")

    out.append("## 五、音频轨（`replay.filename`）\n")
    out.append("| 设备 | 状态对象 | 出现过的曲目数 | 沿剧本“起播”次数 | 我们播？ |")
    out.append("|---|---|---|---|---|")
    uniq = s["clip_unique"]
    triggers = dict(s["clip_triggers"])
    for dev, n in s["states_clip"]:
        out.append(f"| `{dev}` | {n:,} | {len(uniq.get(dev, [])):,} | {triggers.get(dev, 0):,} | "
                   f"{'✅' if dev in ('bgm', 'voice') else '❌'} |")
    out.append(f"| `se`（一次性，藏在命令行） | – | {len(s['se_unique']):,} | {s['se_line_triggers']:,} | ❌ |")
    out.append("")

    out.append("## 六、图片引用\n")
    out.append("- 扩展名：" + ("、".join(f"`.{k}`×{v:,}" for k, v in s["image_ext"][:8]) or "（无）"))
    out.append("- 根目录：" + ("、".join(f"`{k}`×{v:,}" for k, v in s["image_roots"][:8]) or "（无，路径是裸名）"))
    return "\n".join(out) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("xp3")
    ap.add_argument("--json")
    ap.add_argument("--md")
    args = ap.parse_args()

    data, ents = X.parse_index(args.xp3)
    payloads = []
    for e in [x for x in ents if x["name"].lower().endswith(".scn")]:
        try:
            payloads.append((e["name"], X.read_entry(None, data, e)))
        except Exception as exc:                   # noqa: BLE001
            print("read failed:", e["name"], exc, file=sys.stderr)

    stats = audit(payloads)
    print(json.dumps({k: v for k, v in stats.items() if not isinstance(v, list)},
                     ensure_ascii=False, indent=2)[:2000])
    if args.json:
        Path(args.json).write_text(json.dumps(stats, ensure_ascii=False, indent=1), encoding="utf-8")
    if args.md:
        Path(args.md).write_text(render_md(stats), encoding="utf-8")


if __name__ == "__main__":
    main()
