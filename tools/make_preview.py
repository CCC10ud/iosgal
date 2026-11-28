#!/usr/bin/env python3
"""Render an offline preview from a real-slice XP3 (single source of truth).

Both slices use the same KagEngine subset script, so this renderer parses the
actual `scenario/first.ks` inside the archive instead of a duplicated JSON:

  python make_preview.py                            # real-slice.xp3 (linear)
  python make_preview.py --xp3 dist/real-slice-branch.xp3 \
      --out real_branch_preview.html --branch        # with [select] choices
"""
from __future__ import annotations

import argparse
import base64
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
from xp3_fixture import parse_xp3  # noqa: E402


def parse_steps(ks: str):
    steps = []
    labels = {}
    mode = None
    for raw in ks.splitlines():
        line = raw.strip()
        if not line:
            continue
        if line.startswith("*"):
            label = line[1:].split("|")[0].strip()
            labels[label] = len(steps)
            steps.append({"kind": "label", "label": label})
            continue
        if line == "[select]":
            mode = "select"
            steps.append({"kind": "choice", "options": []})
            continue
        if line == "[endselect]":
            mode = None
            continue
        if mode == "select" and line.startswith("[*"):
            body = line[2:-1] if line.endswith("]") else line[2:]
            text, _, target = body.partition("|")
            steps[-1]["options"].append({"text": text.strip(),
                                         "target": target.lstrip("*").strip()})
            continue
        if line.startswith("[jump"):
            m = re.search(r'target=("?)([^\s"\]]+)', line)
            steps.append({"kind": "jump", "target": (m.group(2) if m else "").lstrip("*")})
            continue
        if line.startswith("[bg") or line.startswith("[s]") or line.startswith("["):
            if line in ("[s]", "[end]"):
                steps.append({"kind": "end"})
            continue
        line = line.replace("[l]", "")
        m = re.match(r"^【([^】]+)】(.*)$", line)
        steps.append({"kind": "text",
                      "who": m.group(1) if m else "",
                      "text": (m.group(2) if m else line).strip()})
    return steps, labels


PAGE = """<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>真实游戏切片 · 千恋＊万花</title>
<style>
:root{color-scheme:dark;--ink:#f5f2ea;--dim:#a8b4c6;--panel:rgba(10,14,24,.84);--line:rgba(255,255,255,.14)}
*{box-sizing:border-box}body{margin:0;background:#080b12;color:var(--ink);font-family:-apple-system,"PingFang SC","Microsoft YaHei",sans-serif}
header{padding:18px 22px;border-bottom:1px solid var(--line);display:flex;flex-wrap:wrap;gap:10px;align-items:baseline}
h1{font-size:18px;margin:0;font-weight:650}header span{color:var(--dim);font-size:12px}
main{display:grid;grid-template-columns:minmax(0,1fr) 320px;gap:18px;padding:18px;max-width:1400px;margin:auto}
.stage{position:relative;aspect-ratio:16/9;border:1px solid var(--line);border-radius:12px;overflow:hidden;background:#000}
.stage img{width:100%;height:100%;object-fit:cover;display:block}
.msg{position:absolute;left:4%;right:4%;bottom:5%;min-height:24%;padding:18px 22px;background:var(--panel);border:1px solid var(--line);border-radius:10px;backdrop-filter:blur(8px);display:flex;flex-direction:column;justify-content:center;cursor:pointer}
.who{color:#ffd9a0;font-weight:650;margin-bottom:8px;font-size:15px}.text{font-size:clamp(16px,1.5vw,21px);line-height:1.7}
.hint{position:absolute;right:14px;bottom:8px;color:var(--dim);font-size:11px}
.picks{position:absolute;left:18%;right:18%;top:16%;display:none;flex-direction:column;gap:12px}
.picks button{padding:14px 18px;border-radius:12px;border:1px solid rgba(255,255,255,.28);background:rgba(22,44,75,.94);color:#fff;font-size:17px;cursor:pointer}
.picks button:hover{background:rgba(38,78,128,.96)}
aside{background:rgba(255,255,255,.03);border:1px solid var(--line);border-radius:12px;padding:16px;font-size:13px;line-height:1.7}
aside h2{font-size:14px;margin:0 0 10px}aside code{color:#8fd6ff;font-size:12px;word-break:break-all}
.meta{color:var(--dim);font-size:12px;margin-bottom:14px}.pill{display:inline-block;background:#1d2b40;border-radius:99px;padding:3px 9px;margin:0 4px 4px 0}
@media(max-width:900px){main{grid-template-columns:1fr}}
</style></head><body>
<header><h1>真实游戏切片 · 千恋＊万花</h1><span id="src"></span></header>
<main><div><div class="stage"><img id="bg" alt="游戏背景"><div class="picks" id="picks"></div><div class="msg" id="msg" onclick="next()"><div class="who" id="who"></div><div class="text" id="text"></div></div><div class="hint" id="hint"></div></div></div>
<aside><h2>这一页从哪来</h2><div class="meta" id="meta"></div><div id="files"></div>
<h2 style="margin-top:16px">工程链路</h2><div class="meta">XP3 多段索引 → PSB/SCN 解析 → 对白/选项提取 → KagEngine 子集 .ks → XP3 切片 → iOS 真机渲染。</div></aside></main>
<script>
const D = __DATA__;
let i = D.labels['start'] ?? 0;
document.getElementById('bg').src = D.bg;
document.getElementById('src').textContent = D.source + ' · ' + D.scene;
document.getElementById('meta').innerHTML = D.pills;
document.getElementById('files').innerHTML = D.files.map(f => '<div><code>' + f.name + '</code> · ' + f.size.toLocaleString() + ' B</div>').join('');
const msg = document.getElementById('msg'), picks = document.getElementById('picks');
function showText(s){ picks.style.display='none'; msg.style.display='flex';
  document.getElementById('who').textContent = s.who || '';
  document.getElementById('text').textContent = s.text; }
function showChoices(s){ msg.style.display='none'; picks.style.display='flex'; picks.innerHTML='';
  s.options.forEach(o => { const b=document.createElement('button'); b.textContent=o.text;
    b.onclick=()=>go(D.labels[o.target]); picks.appendChild(b); }); }
function render(){ const s=D.steps[i];
  if(!s){ return; }
  if(s.kind==='text'){ showText(s); document.getElementById('hint').textContent='点击继续'; }
  else if(s.kind==='choice'){ showChoices(s); document.getElementById('hint').textContent='请选择一个选项'; }
  else if(s.kind==='jump'){ go(D.labels[s.target]); }
  else if(s.kind==='end'){ showText({who:'',text:'— 剧情结束 —'}); document.getElementById('hint').textContent='END'; }
  else { i++; render(); } }
function go(n){ if(n===undefined){ document.getElementById('hint').textContent='目标标签不存在'; return; } i=n; render(); }
function next(){ const s=D.steps[i]; if(s && s.kind==='text'){ if(i+1<D.steps.length){ i++; render(); } } }
render();
document.addEventListener('keydown', e => { if(e.key===' '||e.key==='Enter'){e.preventDefault();next();} });
</script></body></html>
"""


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--xp3", default=str(ROOT / "dist" / "real-slice.xp3"))
    ap.add_argument("--out", default=None)
    ap.add_argument("--branch", action="store_true")
    args = ap.parse_args()

    xp3 = Path(args.xp3)
    out = Path(args.out or (ROOT / ("real_branch_preview.html" if args.branch
                                    else "real_slice_preview.html")))
    parsed = parse_xp3(xp3.read_bytes(), collect_data=True)
    files = {e["name"]: e["data"] for e in parsed["entries"]}
    ks = files["scenario/first.ks"].decode("utf-8")
    steps, labels = parse_steps(ks)
    text_count = sum(1 for s in steps if s["kind"] == "text")
    choice_count = sum(1 for s in steps if s["kind"] == "choice")
    pills = (f'<span class="pill">场景 {"507" if args.branch else "114"}</span>'
             f'<span class="pill">{text_count} 句对白</span>'
             + (f'<span class="pill">{choice_count} 组真实选项</span>' if choice_count else '')
             + '<span class="pill">真实背景 PNG</span>')
    data = {
        "scene": ("507・サブ－選択肢ver1.00.ks" if args.branch
                  else "114・芳乃－ＥＰver1.01.ks"),
        "source": "《千恋＊万花》data.xp3 → PSB/SCN 反编译",
        "steps": steps,
        "labels": labels,
        "pills": pills,
        "bg": "data:image/png;base64," + base64.b64encode(files["bg/sora.png"]).decode("ascii"),
        "files": [{"name": e["name"], "size": e["orgSize"]} for e in parsed["entries"]],
    }
    payload = json.dumps(data, ensure_ascii=False).replace("</", "<\\/")
    out.write_text(PAGE.replace("__DATA__", payload), encoding="utf-8")
    print(f"wrote {out} ({out.stat().st_size} bytes, {text_count} lines, "
          f"{choice_count} choices, {len(labels)} labels)")


if __name__ == "__main__":
    main()
