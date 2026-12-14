#!/usr/bin/env python3
"""accept.py — 一条命令验收：包自校验 + 判据 + 反例，全绿才 0。

复验方不用记四五个命令，也不用先想「这个包里哪个目录是主集」：

    # 在解压后的 bundle/ 里
    python3 tools/accept.py

    # 或者直接对着 zip（自己解压到临时目录再验）
    python3 tools/accept.py --zip ../galbox-evidence-m297.zip

    # 仓库里跑（顺带跑静态校验三件套，需要 python3 + 仓库完整）
    python3 tools/accept.py --repo

它做的事，按顺序，任何一步红就停在那一步并返回非 0：

  1. zip 的 sha256 与 README 里写的一致（只在 --zip 模式下）
  2. 包内 SHA256SUMS 逐条校验（`sha256sum -c` 的等价物，纯标准库）
  3. check_frames.py  —— 期望 94 PASS / 0 FAIL（M300 起含 4 条立绘合成判据）
  4. selftest_check_frames.py —— 期望 17 PASS / 0 FAIL（1 正向 + 16 反例）
  5. --repo 时：tests/native.test.py（1594）、tests/ci.test.py（48）、
     tools/verify_native.py（53）

判据的「期望条数」不是硬编码的通过条件，只用来提示「是不是少跑了」：
真正决定红绿的是脚本自己的退出码和 FAIL 计数。
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
CHECK = os.path.join(HERE, "check_frames.py")
SELFTEST = os.path.join(HERE, "selftest_check_frames.py")

# 包里主集/附属集的目录名 -> check_frames 的参数名
SETS = [
    ("frames", None),
    ("modal_frames", "--modal"),
    ("idle_frames", "--idle"),
    ("chap_frames", "--chap"),
    ("slot_frames", "--slot"),
]

# M300：check_frames 89→93（+4 条立绘合成），selftest 13→16（+3 条反例），
# native.test 1594→1601（M300 +7 条立绘断言）→1603（M301 +2 条 [image]/站位断言），
# ci.test 59→67→68（M303 +1 条 repack 断言）。
# ⚠️ native.test 的条数按平台不同（Linux 1603 / Windows 1606），这里写 Linux 值；
# 不一致只告警不判红，别把它当失败。
EXPECT = {"check_frames": 94, "selftest": 17,
          "native.test": 1604, "ci.test": 68, "verify_native": 53}

TOTAL = {"pass": 0, "fail": 0}


def say(line=""):
    print(line, flush=True)


def judge(name, code, out, expect=None):
    """一条验收项：退出码 0 + 输出里 0 FAIL 才算过。"""
    ok = code == 0 and re.search(r"0 FAIL", out) is not None
    got = 0
    m = re.search(r"合计 (\d+) PASS / (\d+) FAIL", out)
    if m:
        got = int(m.group(1))
        ok = ok and int(m.group(2)) == 0
    else:
        m = re.search(r": (\d+) PASS / (\d+) FAIL", out)
        if m:
            got = int(m.group(1))
            ok = ok and int(m.group(2)) == 0
    note = ""
    if expect is not None and got and got != expect:
        # 条数对不上不影响红绿判定，但要提示：说明包里的判据版本和文档不一致
        note = f"（文档写 {expect} 条，实得 {got} 条 —— 判据版本不一致，需核对）"
    say(("  PASS  " if ok else "  FAIL  ") + name + f"：{got} PASS{note}")
    TOTAL["pass" if ok else "fail"] += 1
    if not ok:
        tail = "\n".join(out.strip().splitlines()[-15:])
        say("        失败输出尾部：")
        for line in tail.splitlines():
            say("        " + line)
    return ok


def run(args):
    p = subprocess.run([sys.executable] + args, capture_output=True, text=True)
    return p.returncode, (p.stdout or "") + (p.stderr or "")


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def check_zip_hash(zip_path):
    """zip 自己的哈希：先看同名 .sha256 旁的清单，再看同目录 README.txt。"""
    want = None
    sidecar = zip_path + ".sha256"
    sources = [sidecar, os.path.join(os.path.dirname(os.path.abspath(zip_path)), "README.txt")]
    for src in sources:
        if not os.path.exists(src):
            continue
        with open(src, encoding="utf-8", errors="replace") as fh:
            m = re.search(r"([0-9a-f]{64})", fh.read(), re.I)
        if m:
            want = m.group(1)
            break
    got = sha256_of(zip_path)
    if want is None:
        say(f"  SKIP  zip 自带哈希：没有 .sha256 / README 清单（实得 {got[:16]}…）")
        return True
    ok = want.lower() == got.lower()
    say(("  PASS  " if ok else "  FAIL  ") + f"zip sha256：{got[:16]}…（README {want[:16]}…）")
    TOTAL["pass" if ok else "fail"] += 1
    return ok


def check_manifest(root):
    """包内 SHA256SUMS 逐条校验（等价 sha256sum -c，不依赖外部命令）。"""
    path = os.path.join(root, "SHA256SUMS")
    if not os.path.exists(path):
        say("  FAIL  包内没有 SHA256SUMS")
        TOTAL["fail"] += 1
        return False
    bad, n = [], 0
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            line = line.rstrip("\n")
            if not line.strip():
                continue
            m = re.match(r"([0-9a-fA-F]{64})\s\s(.+)$", line)
            if not m:
                bad.append("格式不对: " + line[:60])
                continue
            h, rel = m.group(1).lower(), m.group(2)
            p = os.path.join(root, rel)
            n += 1
            if not os.path.exists(p):
                bad.append("缺文件: " + rel)
            elif sha256_of(p) != h:
                bad.append("哈希不符: " + rel)
    ok = not bad
    say(("  PASS  " if ok else "  FAIL  ") + f"包内 SHA256：{n - len(bad)}/{n} 条 OK")
    TOTAL["pass" if ok else "fail"] += 1
    for b in bad[:5]:
        say("        " + b)
    return ok


def with_taps(root, sets):
    """taps.log 放在包根（frames/ 旁边），直接喂给 check_frames。"""
    p = os.path.join(root, "taps.log")
    if os.path.exists(p):
        sets += ["--taps", p]
    return sets


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zip", default="", help="证据包 zip 路径（省略则在当前目录找 frames/）")
    ap.add_argument("--repo", action="store_true", help="顺带跑仓库的静态校验三件套")
    ap.add_argument("--keep", action="store_true", help="保留 --zip 解压出来的临时目录")
    args = ap.parse_args()

    tmp = None
    if args.zip:
        zip_path = os.path.abspath(args.zip)
        if not os.path.exists(zip_path):
            say(f"FAIL: 没有这个文件 {zip_path}")
            return 2
        say(f"== zip {os.path.basename(zip_path)}（{os.path.getsize(zip_path):,} B）")
        if not check_zip_hash(zip_path):
            return 1
        tmp = tempfile.mkdtemp(prefix="galbox-accept-")
        with zipfile.ZipFile(zip_path) as zf:
            zf.extractall(tmp)
        root = os.path.join(tmp, "bundle")
        if not os.path.isdir(root):
            root = tmp
        args.repo = False  # 包里的仓库不完整，静态校验要在仓库里跑
    else:
        root = os.getcwd()
        if not os.path.isdir(os.path.join(root, "frames")):
            if not args.repo:
                say("FAIL: 当前目录没有 frames/（要么 cd 进 bundle，要么给 --zip）")
                return 2
            say("== 仓库模式：这里没有证据包帧集，只跑静态校验")
            root = None
            ok = True
            sets = None
        else:
            ok = None
            sets = None

    if root is not None:
        say(f"== 包内自校验 {root}")
        ok = check_manifest(root)

        say("\n== 判据")
        sets = [os.path.join(root, "frames")]
        for d, flag in SETS[1:]:
            p = os.path.join(root, d)
            if os.path.isdir(p) and flag:
                sets += [flag, p]
        sets = with_taps(root, sets)
        code, out = run([CHECK] + sets)
        ok = judge(f"check_frames（主集 + {len(SETS) - 1} 个附属集）", code, out,
                   EXPECT["check_frames"]) and ok

        say("\n== 反例（证明判据会把坏数据判红）")
        code, out = run([SELFTEST] + sets)
        ok = judge("selftest_check_frames（1 正向 + 16 反例）", code, out,
                   EXPECT["selftest"]) and ok
    ok = True if ok is None else ok

    if args.repo:
        say("\n== 仓库静态校验")
        entries = [("tests/native.test.py", "native.test"),
                   ("tests/ci.test.py", "ci.test"),
                   ("tools/verify_native.py", "verify_native")]
        for rel, key in entries:
            if not os.path.exists(rel):
                say(f"  SKIP  {rel}（仓库里没有）")
                continue
            code, out = run([rel])
            ok = judge(rel, code, out, EXPECT.get(key)) and ok

    if tmp and not args.keep:
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)
    elif tmp:
        say(f"\n（临时目录保留：{tmp}）")

    say(f"\n验收合计：{TOTAL['pass']} PASS / {TOTAL['fail']} FAIL")
    if TOTAL["fail"]:
        say("结论：**没通过**，见上面的 FAIL。")
        return 1
    if root is None:
        say("结论：**通过** —— 仓库静态校验全绿（这里没有证据包，没跑帧判据）。")
    else:
        say("结论：**通过** —— 包完整、判据全绿、反例都红。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
