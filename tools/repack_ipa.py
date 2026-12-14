#!/usr/bin/env python3
"""在**没有 macOS**的机器上，把最新 KAG 骨架换进一个已经编好的 ipa。

为什么需要它
------------
`tools/build_native.sh` 要 `xcodebuild`（macOS + Xcode），Linux 云主机没有，
所以 C++ 二进制换不了。但 M300 / M301 的立绘修复**全在 `.tjs` 骨架里**
（`GalBoxKAGParser.tjs`）：合成顺序、按角色槽分层池、服装回退、`[image]`
接线。这些是运行时脚本，替换后立即生效，不需要重编。

做不到什么（必须写清）
----------------------
- **不换二进制**。`GalBoxNative`（Mach-O）还是原来那个，`GalBoxBuild`
  保持与二进制内一致，不冒充新构建。
- C++ 侧的改动（M301 的 `spriteParams` 传 pose|x|y、M302 的 PSB 符号扩展）
  **不在本包里**，要等 macOS runner 重编。

用法
----
  python3 tools/repack_ipa.py --ipa old.ipa --out new.ipa
输出会打印「换了哪些脚本 / 二进制标记 / 骨架标记」，最后调 verify_ipa.py。
"""
from __future__ import annotations

import argparse
import hashlib
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def sha(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def skeleton_files() -> dict[str, Path]:
    """官方层在前、骨架层在后（同名以骨架为准），与 build_native.sh 同序。"""
    out: dict[str, Path] = {}
    for d in (ROOT / "native/KAG/src/original/system", ROOT / "native/KAG/src/system"):
        if not d.is_dir():
            raise SystemExit(f"缺目录 {d}")
        for f in sorted(d.glob("*.tjs")):
            out[f.name] = f
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--ipa", required=True, help="已有 ipa（含 Payload/*.app）")
    ap.add_argument("--out", required=True, help="输出的新 ipa")
    ap.add_argument("--bundle-kag", default=str(ROOT / "dist/fixtures/galbox-kag.xp3"))
    ap.add_argument("--stamp", default=None, help="骨架标记，默认 git 短哈希")
    args = ap.parse_args()

    src = Path(args.ipa).resolve()
    out = Path(args.out).resolve()
    if not src.is_file():
        raise SystemExit(f"找不到 {src}")
    stamp = args.stamp
    if not stamp:
        try:
            stamp = subprocess.check_output(
                ["git", "-C", str(ROOT), "rev-parse", "--short", "HEAD"], text=True
            ).strip()
        except Exception:
            stamp = "unknown"

    work = Path(tempfile.mkdtemp(prefix="galbox-repack-"))
    try:
        import zipfile
        with zipfile.ZipFile(src) as z:
            z.extractall(work)
        pay = work / "Payload"
        apps = [p for p in pay.iterdir() if p.is_dir() and p.suffix == ".app"]
        if len(apps) != 1:
            raise SystemExit(f"Payload 下应只有一个 .app，实得 {len(apps)}")
        app = apps[0]
        exe = app / "GalBoxNative"
        if not exe.is_file():
            raise SystemExit("包里没有可执行文件")
        head = exe.read_bytes()[:4]
        if head not in (b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"):
            raise SystemExit(f"可执行文件不是 Mach-O: {head!r}")

        # 1) 骨架：逐个覆盖（不整目录删，否则"变了哪些"永远等于全部）
        dst = app / "system"
        dst.mkdir(parents=True, exist_ok=True)
        skel = skeleton_files()
        changed = []
        for f in dst.glob("*.tjs"):
            if f.name not in skel:
                f.unlink()          # 旧包里已经不存在的脚本，留着就是幽灵
        for name, path in skel.items():
            target = dst / name
            new = path.read_bytes()
            before = target.read_bytes() if target.exists() else None
            if before != new:
                changed.append(name)
            shutil.copy2(path, target)
        print(f"骨架脚本 {len(skel)} 个 → .app/system/；其中内容变化 {len(changed)} 个"
              + (f"：{', '.join(changed)}" if changed else ""))

        # 2) 内置 KAG 包（自测与设备同一个源）
        kag = Path(args.bundle_kag)
        if kag.is_file() and kag.stat().st_size > 100_000:
            shutil.copy2(kag, app / "demo-game.xp3")
            print(f"内置包 → demo-game.xp3（{kag.stat().st_size} B）")
        else:
            print("::warning::没有可用的 galbox-kag.xp3，内置包保持原样")

        # 3) plist：**不动** GalBoxBuild（它必须与二进制里的构建标记一致），
        #    另记一条 GalBoxSkeleton，标明这里的脚本是哪一个提交的。
        plist = app / "Info.plist"
        p = plistlib.load(open(plist, "rb"))
        p["GalBoxSkeleton"] = stamp
        plistlib.dump(p, open(plist, "wb"))
        print(f"Info.plist: GalBoxBuild={p.get('GalBoxBuild')}（二进制未换，保持不变）"
              f" / GalBoxSkeleton={stamp}")

        # 4) 重打包。必须用 `zip` 而不是 zipfile：要保 unix 权限位与符号链接。
        out.parent.mkdir(parents=True, exist_ok=True)
        if out.exists():
            out.unlink()
        subprocess.run(["zip", "-qry", str(out), "Payload"], cwd=work, check=True)
        print(f"→ {out}  {out.stat().st_size} B  sha256 {sha(out)}")
    finally:
        shutil.rmtree(work, ignore_errors=True)

    # 5) 结构判据（15 条：Mach-O / arm64 / 隐私清单 / 内置包 / 零 WebView）
    rc = subprocess.run([sys.executable, str(ROOT / "tools/verify_ipa.py"), str(out)]).returncode
    if rc != 0:
        raise SystemExit(rc)


if __name__ == "__main__":
    main()
