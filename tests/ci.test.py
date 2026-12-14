#!/usr/bin/env python3
"""Pre-flight the 'no Mac' GitHub Actions release path from Windows.

Everything that can be checked without Xcode is checked here, including a
closed-loop test of verify_ipa.py with BOTH a synthetic valid ipa and several
deliberately broken ones. A verifier that only ever sees empty input proves
nothing, so the fake-good case is mandatory.
"""
import contextlib
import io
import os
import plistlib
import re
import struct
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import verify_ipa  # noqa: E402

P = F = 0


def ok(cond, name, extra=""):
    global P, F
    if cond:
        P += 1
    else:
        F += 1
        print("  FAIL " + name + ((" — " + extra) if extra else ""))


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def exists(rel):
    return os.path.isfile(os.path.join(ROOT, rel))


def auto_triggered(text):
    i = text.find("\non:")
    j = text.find("\njobs:", i)
    seg = text[i:j] if i >= 0 and j > i else ""
    return any(k in seg for k in ("push:", "pull_request:", "schedule:"))


print("[1] 没有 Mac 时的唯一出包链路")
wf_dir = os.path.join(ROOT, ".github", "workflows")
ymls = sorted(f for f in os.listdir(wf_dir) if f.endswith((".yml", ".yaml")))
auto = [f for f in ymls if auto_triggered(read(".github/workflows/" + f))]
ok(auto == ["build-native-ipa.yml"],
   "自动触发的工作流有且只有原生出包这一条", ", ".join(auto))
wf = read(".github/workflows/build-native-ipa.yml")
for token, desc in [("runs-on: macos-", "跑在 macOS runner"),
                    ("tools/xp3_fixture.py", "先生成 XP3 夹具"),
                    ("tools/verify_native.py", "真编译 C++ 内核自检"),
                    ("tests/native.test.py", "原生工程静态校验"),
                    ("tests/ci.test.py", "CI 链路自检"),
                    ("bash tools/build_native.sh", "调用编译脚本"),
                    ("GalBoxNative-ios27-sideload", "上传侧载产物"),
                    ("build-native/xcodebuild.log", "失败时上传构建日志"),
                    ("if-no-files-found: error", "产物缺失必须让 CI 失败")]:
    ok(token in wf, desc)
ok("workflow_dispatch" in wf, "可在 Actions 页面手动重跑")
ok("WANTED_XCODE" in wf and "xcode-select" in wf, "SDK 过旧时可手动指定 Xcode")
legacy = read(".github/workflows/build-ipa.yml") if exists(".github/workflows/build-ipa.yml") else ""
if legacy:
    ok(not auto_triggered(legacy), "已废弃的网页壳工作流不会自动触发")

print("\n[2] Xcode 工程在陌生 runner 上的可编译性")
pbx = read("ios-native/GalBoxNative.xcodeproj/project.pbxproj")
ok("CODE_SIGN_STYLE = Automatic" not in pbx,
   "未设 Automatic 签名（无 team 时会直接报 requires a development team）")
ok(pbx.count("CODE_SIGN_STYLE = Manual;") == 4, "四个构建配置全部 Manual 签名")
ok(pbx.count('DEVELOPMENT_TEAM = "";') == 2, "target 两级显式清空 Team ID")
ok(pbx.count('CODE_SIGN_IDENTITY = "";') == 2, "target 两级显式清空签名身份")
ok('"-lz"' in pbx and "libz.tbd in Frameworks" in pbx, "zlib 双保险链接")
ok("VALIDATE_PRODUCT = NO" in pbx, "关掉 Release 的 archive 校验（无签名会失败）")
ok("LastUpgradeCheck = 1600" in pbx and 'CreatedOnToolsVersion = 16.0' in pbx,
   "工程不标记为由 Xcode 27 创建，旧版 runner 也能打开")
ok('LastUpgradeVersion="1600"' in read(
    "ios-native/GalBoxNative.xcodeproj/xcshareddata/xcschemes/GalBoxNative.xcscheme"),
   "scheme 版本标记同步降级")
ok("../native/Engine" in pbx, "C++ 源码仍以相对路径单一来源引用")

bs = read("tools/build_native.sh")
for token, desc in [("tools/verify_ipa.py", "出包后强制做 ipa 结构校验"),
                    ('tee "$BUILD/xcodebuild.log"', "xcodebuild 日志落盘"),
                    ("CODE_SIGN_STYLE=Manual", "命令行覆盖签名方式"),
                    ('DEVELOPMENT_TEAM=""', "命令行清空 Team ID"),
                    ('"$(uname -s)" != "Darwin"', "非 macOS 明确拒绝而不是假装成功")]:
    ok(token in bs, desc)

# M303：没有 macOS 时也能把新骨架换进已编好的 ipa。前面那条 `!= "Darwin"`
# 明确拒绝假成功，这条给出一条**真能落地**的替代路径，免得只能干等 runner。
rp = read("tools/repack_ipa.py")
ok("Payload" in rp and "GalBoxSkeleton" in rp and
   "GalBoxBuild" in rp and "Mach-O" in rp,
   "M303：repack_ipa.py 只换骨架、不冒充二进制（GalBoxBuild 保持不变、另记 GalBoxSkeleton）")

print("\n[3] 出包所需文件齐备（可被整包上传 GitHub）")
required = [
    "native/Engine/ByteUtils.hpp", "native/Engine/XP3Archive.hpp",
    "native/Engine/XP3Archive.cpp", "native/Engine/KagEngine.hpp",
    "native/Engine/KagEngine.cpp", "native/Tests/engine_cli.cpp",
    "native/Tests/win32_zlib_stub.cpp", "native/Tests/include/zlib.h",
    "tools/xp3_fixture.py", "tools/verify_native.py", "tools/verify_ipa.py",
    "tools/build_native.sh", "tests/native.test.py", "tests/ci.test.py",
    ".github/workflows/build-native-ipa.yml",
    "ios-native/GalBoxNative.xcodeproj/project.pbxproj",
    "ios-native/GalBoxNative.xcodeproj/xcshareddata/xcschemes/GalBoxNative.xcscheme",
    "ios-native/GalBoxNative/AppDelegate.swift",
    "ios-native/GalBoxNative/LibraryViewController.swift",
    "ios-native/GalBoxNative/GameViewController.swift",
    "ios-native/GalBoxNative/GBEngineBridge.h",
    "ios-native/GalBoxNative/GBEngineBridge.mm",
    "ios-native/GalBoxNative/GalBoxNative-Bridging-Header.h",
    "ios-native/GalBoxNative/Info.plist",
    "ios-native/GalBoxNative/PrivacyInfo.xcprivacy",
    "ios-native/GalBoxNative/demo-game.xp3",
    "ios-native/ExportOptions.plist",
]
missing = [r for r in required if not exists(r)]
ok(not missing, "构建链文件无缺失", ", ".join(missing))

print("\n[4] verify_ipa.py 闭环：真包要过，假包要被拒")
# Incompressible padding: 30000 identical bytes deflate to <1KB and would
# trip the (correct) "ipa 非空" size guard for the wrong reason.
PAD = os.urandom(30000)
ARM64 = struct.pack("<II", 0xFEEDFACF, 0x0100000C) + b"\x00" * 24 + PAD
X86 = struct.pack("<II", 0xFEEDFACF, 0x01000007) + b"\x00" * 24 + PAD

APP = "Payload/GalBoxNative.app/"


def info(bundle="com.galbox.native", exe="GalBoxNative"):
    return plistlib.dumps({"CFBundleIdentifier": bundle,
                           "CFBundleExecutable": exe,
                           "CFBundleName": "GalBoxNative",
                           "CFBundlePackageType": "APPL"})


def make_ipa(path, exe=ARM64, bundle="com.galbox.native", with_resources=True,
             with_payload=True, web=False):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        if not with_payload:
            z.writestr("readme.txt", "not an ipa")
            return
        z.writestr(APP + "Info.plist", info(bundle))
        z.writestr(APP + "GalBoxNative", exe)
        if with_resources:
            z.writestr(APP + "PrivacyInfo.xcprivacy", b"<plist/>")
            z.writestr(APP + "demo-game.xp3", b"XP3\r\n \n")
        if web:
            z.writestr(APP + "index.html", b"<html>")
            z.writestr(APP + "app.js", b"// web runtime")


def verdict(path):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        p, f = verify_ipa.check_one(path)
    return p, f, buf.getvalue()


with tempfile.TemporaryDirectory(prefix="galbox-ci-") as tmp:
    cases = [
        ("good.ipa", {}, True),
        ("no_payload.ipa", {"with_payload": False}, False),
        ("not_macho.ipa", {"exe": b"#!/bin/sh\necho fake\n" * 3000}, False),
        ("x86.ipa", {"exe": X86}, False),
        ("web_shell.ipa", {"web": True}, False),
        ("wrong_bundle.ipa", {"bundle": "com.example.legacy"}, False),
        ("no_resources.ipa", {"with_resources": False}, False),
    ]
    for name, kwargs, should_pass in cases:
        path = os.path.join(tmp, name)
        make_ipa(path, **kwargs)
        p, f, out = verdict(path)
        passed = f == 0
        ok(passed == should_pass,
           ("真包通过" if should_pass else "坏包被拒") + ": " + name,
           "%d PASS / %d FAIL" % (p, f))
        # A no-Payload zip legitimately short-circuits early; for everything
        # else the verifier must have exercised real checks, not just "ran".
        floor = 3 if should_pass or kwargs.get("with_payload", True) else 1
        ok(p >= floor, name + " 确实跑出了检查项（不是空跑）", str(p))
        ok("FAIL" in out or should_pass, name + " 判据输出与预期一致")

    # Real-world negative: the old WKWebView shell ipa must never pass.
    old = os.path.join(ROOT, "dist", "GalBox-shell.ipa")
    if os.path.isfile(old):
        p, f, out = verdict(old)
        ok(f > 0, "真实旧网页壳 ipa 被原生校验拒绝", "%d FAIL" % f)

print("\n[7] 外部包能不能被系统认领（M298）")
# 症状复现路径：`data.xp3` 在「文件」里是灰的、点「打开」没反应。原因是系统
# 不认识 .xp3，App 也没声明自己吃它 —— Info.plist 没有 UTImportedTypeDeclarations
# / CFBundleDocumentTypes，AppDelegate 也没有 open url 的入口。
# 这三样任一缺失都靠静态断言挡在这里。
plist_path = os.path.join(ROOT, "ios-native", "GalBoxNative", "Info.plist")
try:
    with open(plist_path, "rb") as fh:
        info = plistlib.load(fh)
except Exception as exc:                                  # noqa: BLE001
    info = None
    ok(False, "Info.plist 能被解析", str(exc))
    # 解析失败就把这条链上的判断一次性判红：否则「plist 坏了」会把后面几条
    # 悄悄跳过，总数变少却看不出来（M298 造反例时踩到过）。
    for name in ("声明了 .xp3 的导入类型（com.galbox.xp3）",
                 ".xp3 的类型带了 xp3 扩展名",
                 ".xp3 类型挂在 public.data 底下（系统才肯让选择器显示它）",
                 "CFBundleDocumentTypes 认领了 .xp3（「打开方式」里才会出现 GalBox）",
                 ".xp3 的角色是 Viewer（不是 Editor）"):
        ok(False, name, "Info.plist 解析失败，无法判断")
if info is not None:
    utis = info.get("UTImportedTypeDeclarations") or []
    xp3 = [u for u in utis if u.get("UTTypeIdentifier") == "com.galbox.xp3"]
    ok(bool(xp3), "声明了 .xp3 的导入类型（com.galbox.xp3）",
       ", ".join(u.get("UTTypeIdentifier", "?") for u in utis))
    if xp3:
        u = xp3[0]
        exts = ((u.get("UTTypeTagSpecification") or {}).get("public.filename-extension") or [])
        ok("xp3" in exts, ".xp3 的类型带了 xp3 扩展名", str(exts))
        ok("public.data" in (u.get("UTTypeConformsTo") or []),
           ".xp3 类型挂在 public.data 底下（系统才肯让选择器显示它）",
           str(u.get("UTTypeConformsTo")))
    docs = info.get("CFBundleDocumentTypes") or []
    claimed = [c for c in docs if "com.galbox.xp3" in (c.get("LSItemContentTypes") or [])]
    ok(bool(claimed), "CFBundleDocumentTypes 认领了 .xp3（「打开方式」里才会出现 GalBox）",
       ", ".join(c.get("CFBundleTypeName", "?") for c in docs))
    if claimed:
        ok((claimed[0].get("CFBundleTypeRole") or "") == "Viewer",
           ".xp3 的角色是 Viewer（不是 Editor）", str(claimed[0].get("CFBundleTypeRole")))

lib = open(os.path.join(ROOT, "ios-native", "GalBoxNative",
                        "LibraryViewController.swift"), encoding="utf-8").read()
ok('UTType(importedAs: "com.galbox.xp3")' in lib,
   "Swift 侧用的是 importedAs（和 plist 同一个标识符）",
   "找不到 UTType(importedAs: \"com.galbox.xp3\")")
ok("GalBoxFileTypes.importable" in lib,
   "选择器允许的类型来自声明过的集合，不是裸 .item")
ok("startAccessingSecurityScopedResource" in lib and
   "stopAccessingSecurityScopedResource" in lib,
   "外部打开的 URL 走了 security scope")
# 关键时序：scope 必须活到异步拷贝结束，不能在本函数出口就 stop。
ok(lib.find("stopAccessingSecurityScopedResource") >
   lib.find("DispatchQueue.global(qos: .userInitiated).async"),
   "security scope 在异步拷贝块里才释放（不是函数一返回就丢）")

print("\n[8] 大包怎么进来（M299：原位连接 vs 拷进 App）")
# 症状：2.31 GB 的 data.xp3 用「拷进 App」等于再占 2.31 GB，系统整包拷还常失败。
# 原位连接只存 security-scoped bookmark，一个字节都不拷。应用两样都有选择。
ok("asCopy: !inPlace" in lib,
   "选择器按模式切换 asCopy（原位模式必须 false，否则系统先拷一份）")
ok("private func linkPicked(_ urls: [URL])" in lib and
   "PackageBookmarks.shared.add(LinkedPackage(" in lib and
   "PackageBookmarks.shared.makeBookmark(url)" in lib,
   "原位连接会建书签并写进书签库（不是只弹个提示）")
ok('inPlace: true' in lib and 'inPlace: false' in lib,
   "两条路都摆进了「添加游戏」菜单（文件夹/文件 × 原位/拷贝）")
ok("startAccessingSecurityScopedResource" in lib and
   lib.find("linkPicked") < lib.find("PackageBookmarks.shared.add("),
   "先拿到 security scope 再建书签（顺序反了会拿到无效书签）")
import re as _re
_leak = _re.findall(r'"[^"\n]*\*\*[^"\n]*"', lib)
ok(not _leak,
   "界面文案里没有 Markdown 强调符号（`**x**` 会原样显示给玩家）%s"
   % ("" if not _leak else "：漏了 " + str(_leak[:2])))
ok("这个位置不支持原地打开" in lib,
   "原位模式被系统 cancelled 时有可操作提示（不然就是「点了没反应」）")

print("\n[9] Windows 本机也能真编译（M299b：自验收时抓到的两个工具链缺陷）")
# 症状：Windows 上先找到 clang++（WinLibs/mingw）时，verify_native 报
# 'XP3Archive.hpp' file not found；修好头文件后又报 undefined reference to
# pthread_mutex_lock。两条都只在 Windows + clang 组合下出现，Linux/macOS 一直绿。
_vn = open(os.path.join(ROOT, "tools", "verify_native.py"), encoding="utf-8").read()
_ab = open(os.path.join(ROOT, "tools", "audio_build.py"), encoding="utf-8").read()
ok('cmd += ["-I", os.path.join(ROOT, "native/Engine")]' in _vn and
   _vn.find('"-I", os.path.join(ROOT, "native/Engine")') < _vn.find('if WIN:', _vn.find("else:")),
   "verify_native：native/Engine 头文件目录对所有平台都传（不再只在非 Windows 分支）")
ok('"-pthread"' in _vn and '"-pthread"' in _ab,
   "两个构建脚本在 Windows 上都链 winpthreads（AudioSystem 的 std::mutex）")

app = open(os.path.join(ROOT, "ios-native", "GalBoxNative",
                        "AppDelegate.swift"), encoding="utf-8").read()
ok("func application(_ app: UIApplication, open url: URL" in app and
   "GalBoxExternalOpen.deliver" in app,
   "AppDelegate 有 open url 入口（「用 GalBox 打开」才有人接）")
ok("launchOptions?[.url]" in app,
   "冷启动从 launchOptions 里取 URL（不然第一次点开会被吃掉）")

print("\n========================================")
print("CI 出包链路校验: %d PASS / %d FAIL" % (P, F))
sys.exit(0 if F == 0 else 1)
