#!/usr/bin/env python3
"""render_visual.py — 把 GalBoxTJS2VisualSnapshot() 的帧序列离线合成 PNG。

渲染语义与 ios-native/GalBoxNative/VisualSceneView.swift 一一对应：
  · 图层按 seq 叠放，全部平铺在舞台上（不嵌套，父层只贡献坐标）
  · 绝对坐标 = 父链 left/top 累加 + 自身 left/top
  · 每层先铺位图（原尺寸，贴在层内 0,0），再叠 fillRect / drawText
  · 层内裁剪、层 alpha = opacity/255、visible=false 不画
  · drawText 字号用宿主透传的 size，单行不二次折行
  · 同一 (layer.id, rev) 的位图跨帧复用（宿主 rgbaOmitted 时靠缓存）

用法：
  python3 tools/render_visual.py <frames目录> <输出目录> [--scale 0.5] [--only 0,5,10]
"""
import argparse
import base64
import io
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

FONT_CANDIDATES = [
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
    "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
    "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
]


def pick_font():
    for p in FONT_CANDIDATES:
        if os.path.exists(p):
            return p
    return None


FONT_PATH = pick_font()
_font_cache = {}


def font(size):
    size = max(6, int(round(size)))
    if size not in _font_cache:
        if FONT_PATH:
            _font_cache[size] = ImageFont.truetype(FONT_PATH, size)
        else:
            _font_cache[size] = ImageFont.load_default()
    return _font_cache[size]


def rgb(color):
    c = int(color) & 0xFFFFFF
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


def abs_origin(layer, lookup):
    x = y = 0.0
    cur = layer.get("parent", -1)
    depth = 0
    while cur is not None and cur >= 0 and depth < 32:
        p = lookup.get(cur)
        if not p:
            break
        x += p.get("left", 0)
        y += p.get("top", 0)
        cur = p.get("parent", -1)
        depth += 1
    return x, y


def layer_image(img, cache, lid):
    rev = img.get("rev", 0)
    hit = cache.get(lid)
    if hit and hit[0] == rev:
        return hit[1]
    w, h = int(img.get("w", 0)), int(img.get("h", 0))
    if w <= 0 or h <= 0:
        return None
    pil = None
    webp = img.get("webp")
    if webp:
        try:
            pil = Image.open(io.BytesIO(base64.b64decode(webp))).convert("RGBA")
        except Exception:
            pil = None
    if pil is None and not img.get("rgbaOmitted"):
        raw = img.get("rgba") or ""
        if raw:
            data = base64.b64decode(raw)
            if len(data) == w * h * 4:
                pil = Image.frombytes("RGBA", (w, h), data)
    if pil is None:
        return hit[1] if hit else None
    cache[lid] = (rev, pil)
    return pil


def render(scene, cache, scale):
    win = scene.get("window", {})
    W = int(win.get("width", 1280) or 1280)
    H = int(win.get("height", 720) or 720)
    canvas = Image.new("RGBA", (W, H), (15, 15, 20, 255))
    layers = sorted(scene.get("layers", []), key=lambda l: l.get("seq", 0))
    lookup = {l["id"]: l for l in layers}
    drawn = {"img": 0, "fill": 0, "text": 0}
    for l in layers:
        if not l.get("visible", False):
            continue
        lw = max(0, int(l.get("width", 0)))
        lh = max(0, int(l.get("height", 0)))
        if lw <= 0 or lh <= 0:
            continue
        alpha = max(0, min(255, int(l.get("opacity", 255))))
        if alpha == 0:
            continue
        tile = Image.new("RGBA", (lw, lh), (0, 0, 0, 0))
        img = l.get("image")
        if img:
            pil = layer_image(img, cache, l["id"])
            if pil is not None:
                # M279：**按层框缩放**，不是原样贴。
                # 立绘层的像素是整张原画（如 446×1706），而层框是剧本要求的
                # 显示尺寸（189×723）。原样贴等于只把左上角一块裁进框里 ——
                # 画面上就是「人物被一条直线切断、头还特别大」。
                # 平台侧按层框缩放，预览必须一致，否则自验看到的是假缺陷。
                if pil.size != (lw, lh):
                    pil = pil.resize((lw, lh), Image.LANCZOS)
                tile.alpha_composite(pil, (0, 0))
                drawn["img"] += 1
        d = ImageDraw.Draw(tile)
        for op in l.get("ops", [])[:64]:
            if op.get("kind") == "fillRect":
                x, y = int(op.get("x", 0)), int(op.get("y", 0))
                w, h = int(op.get("w", 0)), int(op.get("h", 0))
                if w <= 0 or h <= 0:
                    continue
                a = max(0, min(255, int(op.get("opacity", 255))))
                d.rectangle([x, y, x + w - 1, y + h - 1], fill=rgb(op.get("color", 0)) + (a,))
                drawn["fill"] += 1
            elif op.get("kind") == "drawText":
                txt = op.get("text") or ""
                if not txt:
                    continue
                fs = op.get("size") or 0
                if fs <= 0:
                    # 与 VisualSceneView.swift 的 fontSize(for:) 一致（层高/14）。
                    # 旧值 `层高/4` 在 200 高的消息层上会给 50 px —— 预览图
                    # 因此看起来比真机大 ~1.5 倍，被当成引擎字号问题报过一轮。
                    fs = max(6, lh / 14.0)
                d.text((op.get("x", 0), op.get("y", 0)), txt,
                       font=font(fs), fill=rgb(op.get("color", 0xFFFFFF)) + (255,))
                drawn["text"] += 1
        if alpha < 255:
            a = tile.getchannel("A").point(lambda v: v * alpha // 255)
            tile.putalpha(a)
        ox, oy = abs_origin(l, lookup)
        px, py = int(round(ox + l.get("left", 0))), int(round(oy + l.get("top", 0)))
        # 与 UIView.clipsToBounds 一致：只贴落在舞台内的部分
        sx0, sy0 = max(0, -px), max(0, -py)
        dx0, dy0 = max(0, px), max(0, py)
        cw = min(lw - sx0, W - dx0)
        ch = min(lh - sy0, H - dy0)
        if cw <= 0 or ch <= 0:
            continue
        canvas.alpha_composite(tile.crop((sx0, sy0, sx0 + cw, sy0 + ch)), (dx0, dy0))
    if scale != 1.0:
        canvas = canvas.resize((max(1, int(W * scale)), max(1, int(H * scale))), Image.LANCZOS)
    return canvas.convert("RGB"), drawn


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frames")
    ap.add_argument("out")
    ap.add_argument("--scale", type=float, default=0.5)
    ap.add_argument("--only", default="")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    files = sorted(f for f in os.listdir(a.frames) if f.endswith(".json"))
    only = set(int(x) for x in a.only.split(",") if x.strip()) if a.only else None
    cache = {}
    for f in files:
        idx = int(f[1:-5])
        scene = json.load(open(os.path.join(a.frames, f), encoding="utf-8"))
        # 缓存要按帧顺序喂，即使这一帧不输出
        img, drawn = render(scene, cache, a.scale if (only is None or idx in only) else 0.01)
        if only is not None and idx not in only:
            continue
        dst = os.path.join(a.out, f.replace(".json", ".png"))
        img.save(dst)
        print("%s -> %s  img=%d fill=%d text=%d" % (f, os.path.basename(dst),
                                                   drawn["img"], drawn["fill"], drawn["text"]))


if __name__ == "__main__":
    main()