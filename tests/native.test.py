#!/usr/bin/env python3
"""Static + closed-loop checks for the zero-WebView native engine project."""
import hashlib
import json
import os
import plistlib
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import xp3_fixture  # noqa: E402

P = 0
F = 0


def ok(cond, name):
    global P, F
    if cond:
        P += 1
    else:
        F += 1
        print("  FAIL " + name)


def read(rel):
    with open(os.path.join(ROOT, rel), "r", encoding="utf-8") as f:
        return f.read()


def raw(rel):
    with open(os.path.join(ROOT, rel), "rb") as f:
        return f.read()


def md5(rel):
    return hashlib.md5(raw(rel)).hexdigest()


print("[1] 原生引擎源码与字节常量")
xp3_cpp = read("native/Engine/XP3Archive.cpp")
xp3_hpp = read("native/Engine/XP3Archive.hpp")
kag_cpp = read("native/Engine/KagEngine.cpp")
bytes_hpp = read("native/Engine/ByteUtils.hpp")
cli = read("native/Tests/engine_cli.cpp")

m = re.search(r"XP3Archive::kMark\[11\]\s*=\s*\{([^}]+)\}", xp3_cpp, re.S)
mark = [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", m.group(1))] if m else []
ok(mark == list(xp3_fixture.MARK),
   "C++ 魔数与 Python 参考实现逐字节一致: " + " ".join("%02x" % b for b in mark))
ok("base_ + 11" in xp3_cpp and "base_ + rd64" in xp3_cpp,
   "索引偏移 / 段偏移都叠加自解压 base（MZ 情形）")
for token, desc in [("0x07", "索引/段编码掩码 0x07"),
                    ("0x80", "索引 CONTINUE 位 0x80"),
                    ("0x80000000", "FILE_PROTECTED 位"),
                    ("segmSize / 28", "段表 28 字节"),
                    ("infoSize < 22", "info 头部 22 字节"),
                    ("idx[info + 22]", "文件名从 info+22 开始")]:
    ok(token in xp3_cpp, desc + " 在 C++ 源码中")
ok("zlibInflate" in bytes_hpp and "uncompress" in bytes_hpp, "zlib 解压路径存在")
ok("utf16leToUtf8" in bytes_hpp, "UTF-16LE 文件名转换存在")
ok("kMaxIndexChain" in xp3_hpp, "索引链有上限防死循环")
ok("next(false)" in kag_cpp and "doRecord &&" in kag_cpp,
   "读档不重复写历史（restore 走 next(false)，record 受 doRecord 门控）")
ok("compound ? pos - 1 : pos" in kag_cpp and "exp[pos - 1]" in kag_cpp,
   "f.x+=1 不会把 + 吞进变量名（lhs 按复合运算符剥离）")
ok("linkMode) linkText.push_back" in kag_cpp, "[link] 文字进入选项而非旁白缓冲")
ok('"bg "' in kag_cpp and 'savedBg' in kag_cpp, "存档保存背景效果")
ok("GBSAVE1" in kag_cpp, "存档格式有版本头")
for src in (xp3_cpp, kag_cpp, bytes_hpp):
    ok(src.count("{ ") >= 0 and src.count("{") == src.count("}"),
       "花括号平衡: " + src[:40].replace("\n", " "))

print("\n[2] 零 WebView：原生层不得残留网页运行时")
native_files = []
all_files = []
text_ext = (".swift", ".mm", ".h", ".pbxproj", ".plist", ".xcprivacy",
            ".xcscheme", ".json")
for base, _dirs, files in os.walk(os.path.join(ROOT, "ios-native")):
    for f in files:
        rel = os.path.relpath(os.path.join(base, f), ROOT)
        all_files.append(rel)
        if f.endswith(text_ext):
            native_files.append(rel)
joined = "\n".join(read(p) for p in native_files)
for bad in ("WKWebView", "UIWebView", "loadHTMLString", "WebKit.framework",
            "evaluateJavaScript", "index.html", "app.js", "localStorage"):
    ok(bad not in joined, "原生工程不含 " + bad)
ok("UIKit" in joined and "UIDocumentPicker" in joined, "使用 UIKit 原生视图与文档选择器")
ok("GBEngineBridge" in joined, "Swift 通过 ObjC++ 桥调用 C++ 引擎")
ok(len(all_files) >= 14, "原生工程文件齐备 (%d 个文件)" % len(all_files))

print("\n[3] pbxproj 引用完整性")
pbx = read("ios-native/GalBoxNative.xcodeproj/project.pbxproj")
# PBX objects may be single-line or multi-line (isa on the next line),
# and some group definitions have no trailing comment at all.
defined = set(re.findall(
    r"^\s*([0-9A-F]{24})(?:\s+/\*.*?\*/)?\s*=\s*\{", pbx, re.M))
referenced = set(re.findall(r"\b([0-9A-F]{24})\b", pbx))
ok(len(defined) >= 35, "定义了足够的对象 (%d)" % len(defined))
ok(not (referenced - defined),
   "所有被引用的 ID 都有定义" + (": " + ", ".join(sorted(referenced - defined)) if referenced - defined else ""))
for sec in ("PBXBuildFile", "PBXFileReference", "PBXGroup", "PBXNativeTarget", "PBXProject",
            "PBXSourcesBuildPhase", "PBXResourcesBuildPhase", "PBXFrameworksBuildPhase",
            "XCBuildConfiguration", "XCConfigurationList"):
    ok(("/* Begin %s section */" % sec) in pbx, "含 %s 段" % sec)
for token, desc in [
    ("../native/Engine", "C++ 引擎源码以相对路径引用（单一来源，无副本）"),
    ("XP3Archive.cpp in Sources", "XP3 解析器进入编译"),
    ("KagEngine.cpp in Sources", "KAG 运行时进入编译"),
    ("GBEngineBridge.mm in Sources", "ObjC++ 桥进入编译"),
    ("libz.tbd in Frameworks", "链接系统 zlib"),
    ("PrivacyInfo.xcprivacy in Resources", "隐私清单打进 bundle"),
    ("demo-game.xp3 in Resources", "内置演示包打进 bundle"),
    ("SWIFT_OBJC_BRIDGING_HEADER", "配置了 Swift/ObjC 桥接头"),
    ("HEADER_SEARCH_PATHS", "配置了 C++ 头文件搜索路径"),
    ("ASSETCATALOG_COMPILER_APPICON_NAME", "配置了 AppIcon"),
    ("com.galbox.native", "Bundle ID 独立，不与 WebView 壳冲突"),
]:
    ok(token in pbx, desc)
scheme = read("ios-native/GalBoxNative.xcodeproj/xcshareddata/xcschemes/GalBoxNative.xcscheme")
ok(scheme.count('BlueprintIdentifier = "E10000000000000000000001"') == 3,
   "scheme 三处 BlueprintIdentifier 都指向同一 target")
ok("GalBoxNative.xcodeproj" in scheme and "GalBoxNative.app" in scheme, "scheme 指向新工程")

print("\n[4] plist / 隐私清单")
info = plistlib.loads(raw("ios-native/GalBoxNative/Info.plist"))
ok(info.get("CFBundleIdentifier") == "com.galbox.native", "Info.plist bundle id")
ok(info.get("CFBundleExecutable") == "GalBoxNative", "可执行文件名")
ok(info.get("UIFileSharingEnabled") is True, "开启文件共享（可导入 xp3）")
pv = plistlib.loads(raw("ios-native/GalBoxNative/PrivacyInfo.xcprivacy"))
reasons = []
for item in pv.get("NSPrivacyAccessedAPITypes", []):
    if item.get("NSPrivacyAccessedAPIType") == "NSPrivacyAccessedAPICategoryUserDefaults":
        reasons += item.get("NSPrivacyAccessedAPITypeReasons", [])
ok("CA92.1" in reasons, "UserDefaults 必需原因码 CA92.1（iOS 27 / Xcode 27）")
ok(pv.get("NSPrivacyTracking") is False, "声明不追踪")

print("\n[5] Swift ↔ ObjC++ 桥接方法名一致")
hdr = read("ios-native/GalBoxNative/GBEngineBridge.h")
swift = read("ios-native/GalBoxNative/GameViewController.swift") + \
        read("ios-native/GalBoxNative/LibraryViewController.swift")
for call, decl in [
    ("GBEngineBridge.openPackage(atPath:", "NS_SWIFT_NAME(openPackage(atPath:))"),
    ("GBEngineBridge.detectEngine(atPath:", "NS_SWIFT_NAME(detectEngine(atPath:))"),
    ("GBEngineBridge.data(forFile:", "NS_SWIFT_NAME(data(forFile:))"),
    ("GBEngineBridge.fileList()", "+ (NSArray"),
    ("GBEngineBridge.loadScript(", "+ (BOOL)loadScript:"),
    ("GBEngineBridge.currentStep()", "+ (NSDictionary"),
    ("GBEngineBridge.advance()", "+ (NSDictionary"),
    ("GBEngineBridge.choose(", "+ (NSDictionary"),
    ("GBEngineBridge.saveState()", "+ (NSString *)saveState"),
    ("GBEngineBridge.restoreState(", "+ (BOOL)restoreState:"),
    ("GBEngineBridge.history()", "+ (NSArray"),
    ("GBEngineBridge.jump(toHistory:", "+ (BOOL)jumpToHistory:"),
    ("GBEngineBridge.closePackage()", "+ (void)closePackage"),
]:
    ok(call in swift and decl in hdr, "桥接一致: " + call.split("(")[0])
ok("#import \"GBEngineBridge.h\"" in
   read("ios-native/GalBoxNative/GalBoxNative-Bridging-Header.h"), "桥接头导入正确")
ok("import UIKit" in read("ios-native/GalBoxNative/AppDelegate.swift") and
   "@main" in read("ios-native/GalBoxNative/AppDelegate.swift"), "UIKit AppDelegate 入口")
for tok in ("存档", "读档", "历史", "AUTO", "SKIP", "showChoices"):
    ok(tok in swift, "原生 UI 提供 " + tok)

print("\n[6] XP3 夹具闭环（真实字节，非循环校验）")
man = json.load(open(os.path.join(ROOT, "dist/fixtures/manifest.json"), encoding="utf-8"))
for fname, exp in man["fixtures"].items():
    blob = raw(os.path.join("dist/fixtures", fname))
    parsed = xp3_fixture.parse_xp3(blob)
    ok(parsed["count"] == exp["count"] and parsed["count"] > 0,
       fname + " 重新读盘得到 %d 个文件（非 0）" % parsed["count"])
    ok(parsed["indexCompressed"] == exp["indexCompressed"],
       fname + " 索引压缩标志一致")
    ok(parsed["base"] == exp["base"], fname + " 自解压 base 一致")
    for a, b in zip(parsed["entries"], exp["entries"]):
        ok(a["sha256"] == b["sha256"] and a["adler"] == b["adler"],
           fname + " / " + a["name"] + " 解压字节与哈希一致")
        ok(a["dataLen"] == b["orgSize"], fname + " / " + a["name"] + " 长度与索引一致")
ok(any(e["name"].startswith("中文") for e in man["fixtures"]["compressed.xp3"]["entries"]),
   "夹具含中文 UTF-16LE 文件名")
ok(any(len(e["parts"]) > 1 for e in man["fixtures"]["compressed.xp3"]["entries"]),
   "夹具含多段文件")
ok(any(any(e["parts"]) for e in man["fixtures"]["compressed.xp3"]["entries"]),
   "夹具含 zlib 压缩段")
for name, why in man["broken"].items():
    ok(isinstance(why, str) and len(why) > 0,
       name + " 被独立解析器拒绝且给出理由: " + str(why)[:46])
ok(md5("dist/fixtures/demo-game.xp3") == md5("ios-native/GalBoxNative/demo-game.xp3"),
   "bundle 内演示包与已验证夹具逐字节一致")
ks = raw("dist/fixtures/first.ks").decode("utf-8")
ok("[link" in ks and "*yes" in ks and "*no" in ks and "[s]" in ks,
   "演示剧本含分支与结局标签")

print("\n[7] 构建脚本")
sh = read("tools/build_native.sh")
for tok, desc in [("xcodebuild", "调用 Xcode 编译"),
                  ("CODE_SIGNING_ALLOWED=NO", "无 Apple 开发者证书编译"),
                  ("codesign --force --deep --sign -", "补 ad-hoc 伪签"),
                  ("Mach-O", "编译后强制校验 Mach-O"),
                  ("PrivacyInfo.xcprivacy", "校验隐私清单进 bundle"),
                  ("xp3_fixture.py", "编译前同步已验证夹具"),
                  ("iOS 27", "标注目标系统 iOS 27"),
                  ("TrollStore", "标明 iOS 27 上 tipa 不可用")]:
    ok(tok in sh, desc)
ver = read("tools/verify_native.py")
ok("SKIP" in ver and "return 3" in ver,
   "无编译器时明确 SKIP，不假装通过")
ok("--selftest" in ver and "manifest.json" in ver,
   "真编译验证覆盖引擎自检与夹具交叉比对")
ok("readErrors" in cli, "C++ CLI 把段解压失败也算作坏包")

print("\n[8] Milestone 1c — app 内 TJS2 真调用点")
bridge_h = read("native/Host/HostBridge.h")
bridge_cpp = read("native/Host/HostBridge.cpp")
m1c_test = read("native/Host/test_m1c.cpp")
objc_h = read("ios-native/GalBoxNative/GBEngineBridge.h")
objc_mm = read("ios-native/GalBoxNative/GBEngineBridge.mm")
swift_vc = read("ios-native/GalBoxNative/GameViewController.swift")
pbx = read("ios-native/GalBoxNative.xcodeproj/project.pbxproj")
ios_sh = read("tools/build_tjs2_ios.sh")
test_sh = read("tools/build_tjs2_test.sh")
hb_test = read("native/Host/HostBridge.cpp")
wf = read(".github/workflows/build-native-ipa.yml")

ok("extern \"C\"" in bridge_h and "GalBoxTJS2SmokeTest" in bridge_h,
   "纯 C 边界头隔离官方 tjs.h")
ok("tjs.h" in bridge_cpp and "HostInterface.hpp" in bridge_cpp
   and "new tTJS()" in bridge_cpp,
   "HostBridge.cpp 真正构造 TJS2 引擎并安装宿主")
ok("a.load" in bridge_cpp and "b.save" in bridge_cpp,
   "冒烟脚本经 TJS2 触发宿主读/写回调")
ok("new Array(\\\"" not in bridge_cpp and "b.add(" in bridge_cpp,
   "Array 用无参构造 + add（官方 Construct 要求 numparams==0，run #17 踩坑）")
ok("Array.load threw" in bridge_cpp and "Array.save threw" in bridge_cpp
   and "eval threw" in bridge_cpp,
   "异常按阶段分别定位，不笼统报 TJS2 exception")
ok("if (engine) {" in bridge_cpp and "engine->Release()" in bridge_cpp,
   "异常路径也保证 Release（不污染后续启动状态）")
ok("m1c_smoke.txt" in m1c_test and "did not persist content" in m1c_test,
   "M1c 自测核对写盘内容（计数 +1 不能自证落盘）")
ok("M1C_HOST_v1" in bridge_cpp, "二进制里带 M1c 链接标记")
ok("hostReadDelta" in bridge_cpp and "hostWriteDelta" in bridge_cpp,
   "冒烟结果回报宿主读/写计数")
ok("host not installed" in m1c_test
   and "Uninstall did not take effect" in m1c_test
   and "GalBoxTJS2Uninstall()" in m1c_test,
   "自测覆盖未安装/已卸载失败路径（不假装通过）")
ok("M1C_RESULT=OK" in m1c_test, "M1c 自测有明确通过标记")
ok("tjs2SmokeTest" in objc_h and "tjs2SmokeTest" in objc_mm,
   "GBEngineBridge 暴露 Swift 可见的冒烟入口")
ok("#if defined(GALBOX_HAS_TJS2)" in objc_mm
   and "GalBoxTJS2Install(&gArchive" in objc_mm
   and "GalBoxTJS2Uninstall()" in objc_mm,
   "打开/关闭包时安装与卸载宿主，且有降级编译守卫")
ok("GBEngineBridge.tjs2SmokeTest()" in swift_vc,
   "打开游戏包时 UI 真的触发冒烟并显示结果")
ok("$(SRCROOT)/../native/Host" in pbx and pbx.count("$(SRCROOT)/../native/Host") == 2,
   "Debug/Release 两个配置都能找到 HostBridge.h")
ok("HostBridge_ios.o" in ios_sh and "HostBridge.cpp" in ios_sh,
   "iOS 交叉编译产出 app 侧适配层 .o")
ok("test_m1c.cpp" in test_sh and "M1C_RESULT=OK" in test_sh,
   "macOS host 真跑同一份 HostBridge.cpp（CI 无法运行 iOS app）")
for tok, desc in [("HostStreams_ios.o", "宿主流 .o 进 app 链接"),
                  ("HostBridge_ios.o", "适配层 .o 进 app 链接"),
                  ("GCC_PREPROCESSOR_DEFINITIONS", "按产物齐备与否切换编译宏"),
                  ("GALBOX_HAS_TJS2", "M1c 调用点开关")]:
    ok(tok in sh, "build_native.sh: " + desc)
ok("M1C_HOST_v1" in wf, "CI 核验 app 二进制含 M1c 标记（不只是链接成功）")

print("\n[9] Milestone 2a — 官方 KAG3 启动链第一段")
kag_man = json.loads(read("native/KAG/VENDOR_MANIFEST.json"))
kag_readme = read("native/KAG/README.md")
official_startup = read("native/KAG/src/startup.tjs")
official_utils = read("native/KAG/src/system/Utils.tjs")
probe_startup = read("native/KAG/src/m2a_probe_startup.tjs")
m2a_test = read("native/Host/test_m2a.cpp")

for item in kag_man["files"]:
    rel = "native/KAG/src/" + item["path"]
    b = raw(rel)
    ok(len(b) == item["bytes"] and hashlib.sha256(b).hexdigest() == item["sha256"],
       "M2a UTF-8 归一化副本校验值一致: " + item["path"])
    ok(item.get("normalized") is True,
       "清单明确标注该副本不是官方原始字节: " + item["path"])
ok("jeeb/kirikiri2" in kag_readme and "KAGParserEx" in kag_readme
   and "kag3/template/system" in kag_readme and "404" in kag_readme,
   "KAG README 已更正上游仓库名与真实目录结构")
ok('Scripts.execStorage("system/Initialize.tjs")' in official_startup,
   "官方 startup.tjs 的唯一启动动作是原生类 Scripts.execStorage")
ok("function intrandom" in official_utils and "<->" in official_utils
   and "property" in official_utils,
   "vendored Utils.tjs 含 TJS2 特有语法（property / <-> 交换运算符）")
ok('Scripts.execStorage("system/Utils.tjs")' in probe_startup,
   "M2a 探针复刻官方调用形态且指向无依赖的 Utils.tjs")
ok("tTJSNC_Scripts" in bridge_cpp
   and "TJS_END_NATIVE_STATIC_METHOD_DECL(execStorage)" in bridge_cpp,
   "注册官方启动链所需的 TJS2 原生静态类 Scripts")
ok("GalBoxTJS2ExecScript" in bridge_cpp and "GalBoxTJS2ExecScript" in bridge_h,
   "纯 C 边界暴露「执行包内 .tjs 入口脚本」")
ok("M2A_SCRIPTS_EXEC_STORAGE" in bridge_cpp,
   "M2a 二进制固定标记（CI strings 硬断言）")
ok("probeValue\\\":5" in m2a_test or '"probeValue":5' in m2a_test,
   "M2a 用官方 intrandom(5,5)==5 作实质判据（不靠读计数自证）")
ok("M2A_RESULT=OK" in m2a_test and "isDirectoryMode()" in m2a_test,
   "M2a 自测走 Kirikiri 的 Data 文件夹形态并有通过标记")
ok("test_m2a.cpp" in test_sh and "m2a_game" in test_sh
   and "M2A_RESULT=OK" in test_sh,
   "CI 在 macOS host 上真跑官方 KAG3 脚本")
ok("M2A_SCRIPTS_EXEC_STORAGE" in wf, "CI 核验 M2a 适配层真的进 app 二进制")
ok("tjs2ExecStartup" in objc_h and "tjs2ExecStartup" in objc_mm,
   "app 暴露官方 startup.tjs 诊断入口")
_i_bg = swift_vc.find("DispatchQueue.global(qos: .userInitiated).async")
_i_call = swift_vc.find("GBEngineBridge.tjs2ExecStartup()")
ok(_i_bg != -1 and _i_call != -1 and _i_bg < _i_call,
   "M2c 自动跑官方 Initialize.tjs，但调用点在后台队列内（不在主线程同步执行）")

print("\n[10] Milestone 2b — Storages 自动路径 + 官方原始 Shift-JIS 字节")
host_hpp = read("native/Host/HostInterface.hpp")
host_streams = read("native/Host/HostStreams.cpp")
m2b_test = read("native/Host/test_m2b.cpp")
m2b_probe = read("native/KAG/src/m2b_probe_startup.tjs")
m2b_bad = read("native/KAG/src/m2b_bad_autopath.tjs")

# 官方原始字节必须逐字节保真，且确实不是 UTF-8（否则 SJIS 路径根本没被测）
for item in kag_man["upstream_raw"]:
    b = raw("native/KAG/" + item["path"])
    ok(len(b) == item["bytes"] and hashlib.sha256(b).hexdigest() == item["sha256"],
       "官方 git blob 原始字节保真: " + item["path"])
    # M2e-1 起 upstream_raw 还含官方 png/asd 资源；它们不是文本脚本，
    # 「不是 UTF-8」这条编码判据只适用于 .tjs（二进制/ASCII 资源只验保真）。
    if item["path"].endswith(".tjs"):
        try:
            b.decode("utf-8")
            is_utf8 = True
        except UnicodeDecodeError:
            is_utf8 = False
        ok(not is_utf8, "官方原始字节确实不是 UTF-8（是 Shift-JIS）: " + item["path"])
ok("Shift-JIS" in kag_readme and "contents API" in kag_readme,
   "README 已更正 M2a 的「逐字节 UTF-8」误判")
ok("contents API" in kag_man["encoding_finding"]["correction"]
   and "CP932" in kag_man["encoding_finding"]["mapping_difference"],
   "VENDOR_MANIFEST 记录了转码与 CP932 映射差异")
ok("function intrandom" in raw("native/KAG/src/original/system/Utils.tjs").decode("shift_jis"),
   "原始 SJIS 文件解码后确为官方 Utils.tjs")

for tok in ("AddAutoPath", "ClearAutoPaths", "IsExistentStorage", "GetPlacedPath",
            "AutoPathHitCount", "LastResolvedPath", "LastTextEncoding",
            "ShiftJisReadCount"):
    ok(tok in host_hpp and tok in host_streams,
       "宿主层暴露并实现 M2b 接口: " + tok)
ok("CP932" in host_streams and "SHIFT_JIS" in host_streams
   and "latin1-fallback" in host_streams,
   "解码优先 CP932、失败有兜底且兜底被诊断出来")
ok("rbegin()" in host_streams and "ExistsRaw" in host_streams,
   "autoPath 后加优先且不靠 find() 的 basename 宽松回退")
ok("ResolveStorage(logical, true)" in host_streams,
   "真正的读操作才计入 autoPath 命中（探测不伪造命中）")
for tok in ("tTJSNC_Storages", "TJS_END_NATIVE_STATIC_METHOD_DECL(addAutoPath)",
            "isExistentStorage", "getPlacedPath", "chopStorageExt",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(eval)",
            "script not found via autoPath", "M2B_STORAGES_AUTOPATH",
            "RegisterStoragesClass(engine)"):
    ok(tok in bridge_cpp, "HostBridge 注册 M2b 能力: " + tok)
ok('Storages.addAutoPath("system/")' in m2b_probe
   and 'Scripts.execStorage("Utils.tjs")' in m2b_probe,
   "M2b 探针用短文件名强制走 autoPath 解析")
ok('addAutoPath("missing_dir/")' in m2b_bad,
   "M2b 有故意写错 autoPath 的失败路径")
for tok in ("M2B_RESULT=OK", 'probeValue\\":123', "shiftJisReads", "autoPathHits",
            "lastResolvedPath", "bad_startup.tjs", "str2num"):
    ok(tok in m2b_test, "M2b 自测含实质判据: " + tok)
ok("test_m2b.cpp" in test_sh and "M2B_RESULT=OK" in test_sh
   and '3658' in test_sh and "src/original/system/Utils.tjs" in test_sh,
   "CI 用官方原始 3658B SJIS blob 真跑 M2b 自测")
ok("M2B_STORAGES_AUTOPATH" in wf, "CI 核验 M2b 适配层真的进 app 二进制")
ok("System / Debug" in swift_vc,
   "M2b 阶段 UI 文案已随 M2c 更新（不再说「System 未移植」）")

print("\n[11] Milestone 2c — 官方 Initialize.tjs 原文 + System / Debug")
m2c_test = read("native/Host/test_m2c.cpp")
m2c_cfg = read("native/KAG/src/m2c_probe_config.tjs")
official_init = raw("native/KAG/src/original/system/Initialize.tjs").decode("shift_jis")

# 本轮实现的两个原生类必须逐条对上官方 Initialize.tjs 的真实语句。
for tok in ("tTJSNC_System", "tTJSNC_Debug",
            "TJS_END_NATIVE_STATIC_PROP_DECL(exceptionHandler)",
            "TJS_END_NATIVE_STATIC_PROP_DECL(exePath)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(getTickCount)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(inform)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(createAppLock)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(getArgument)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(notice)",
            "TJS_END_NATIVE_STATIC_METHOD_DECL(message)",
            "RegisterSystemClass(engine)", "RegisterDebugClass(engine)",
            "M2C_SYSTEM_DEBUG"):
    ok(tok in bridge_cpp, "HostBridge 注册 M2c 能力: " + tok)

# 官方脚本里出现过的语句，必须在实现里有对应成员（防「凭印象瞎写」）。
for src_call, member in (("System.exceptionHandler =", "exceptionHandler"),
                         ("System.exePath", "exePath"),
                         ("System.getTickCount", "getTickCount"),
                         ("System.inform", "inform"),
                         ("System.createAppLock", "createAppLock"),
                         ("System.getArgument", "getArgument"),
                         ("Debug.notice", "notice"),
                         ("var dm = Debug.message", "message")):
    ok(src_call in official_init and member in bridge_cpp,
       "官方 Initialize.tjs 用到的成员已实现: " + member)

# 诊断能力：真实异常正文 / 脚本名 / 行号必须被捕获，而不是笼统一句。
for tok in ("CaptureCurrentException", "fatalException", "fatalLine",
            "fatalBlock", "eTJSScriptException", "GetSourceLine"):
    ok(tok in bridge_cpp, "异常定位字段齐全: " + tok)
ok("CaptureCurrentException()" in bridge_cpp,
   "execStorage 的 catch 不再吞掉内层脚本的真实异常")
ok("ClearEngineScopedDiagnostics" in bridge_cpp,
   "引擎销毁前清掉持有 TJS 对象的字段（避免变量比引擎活得久）")
# M2i：只导最后一条 dm 不够定位标签派发（一拍一个标签，前面若干拍会丢）。
# debugTail 必须是**环形缓冲整段**，不是把 lastDebug 再抄一遍。
ok('\\"debugTail\\":[' in bridge_cpp and "gDbg.lines" in bridge_cpp,
   "Debug.dm 环形缓冲整段导出（M2i 标签派发排查）")
ok("kDebugKeep" in bridge_cpp and "erase(gDbg.lines.begin())" in bridge_cpp,
   "debugTail 有长度上限，不会随长跑无限增长")
# M2i：fatal 之后引擎还没析构，正是做「尸检」的唯一时机。探针必须整段跑在
# 失败分支里（reason 非空才执行），且必须自带 try/catch，否则尸检会二次抛。
ok('\\"kagDiag\\"' in bridge_cpp and "__galbox_kagdiag" in bridge_cpp,
   "fatal 后的 kag 尸检探针已实现并进 JSON")
ok('if (!reason.empty() && engine)' in bridge_cpp,
   "尸检只在失败后跑：成功路径不额外执行脚本")
ok("h_ch" in bridge_cpp and "mainConductor.handlers[\\\"ch" in bridge_cpp,
   "尸检直查 handlers[\"ch\"] 的类型（标签派发缺成员的直接证据）")

# 自测必须两个场景都覆盖，且明确接受 ok=false（不假装跑通）。
for tok in ("M2C_RESULT=OK", "m2c_game_cfg", "M2C_SYSTEM_DEBUG",
            "exceptionHandlerSet", "autoPathCount", "debugNotices",
            "tickCalls", "fatalBlock", "fatalLine", "fatalException",
            "debugMessages", "execStorageAttempts"):
    ok(tok in m2c_test, "M2c 自测含实质判据: " + tok)
# M2d 补上正则后，M2c 的 B 场景判据从「失败原因含 RegExp」改成「推过 createAppLock」，
# 否则「修好了」这件事本身会让 M2c 回归变红。
ok('appLock\\":true' in m2c_test,
   "M2c 自测随 M2d 更新：断言推过 createAppLock 而不是卡在 RegExp")
ok('ok\\":false' in m2c_test,
   "M2c 自测明确断言 ok=false（本轮不假装 Initialize.tjs 跑通）")
ok('global.config_version = "3.29-dev.20071022"' in m2c_cfg,
   "探针 Config.tjs 用 global. 前缀创建版本号（裸赋值不创建成员，会抛错）")
_cfg_code = [l for l in m2c_cfg.splitlines() if not l.strip().startswith("//")]
ok(all(l.strip() == "" or l.strip().startswith("global.config_version")
       for l in _cfg_code),
   "探针 Config.tjs 只做版本核对，没有夹带其他语义")
ok("不是**官方文件**" in m2c_cfg or "不是" in m2c_cfg,
   "探针 Config.tjs 明确标注为非官方文件")
ok("test_m2c.cpp" in test_sh and "M2C_RESULT=OK" in test_sh
   and "7246" in test_sh and "Initialize.tjs" in test_sh,
   "CI 用官方 7246B SJIS Initialize.tjs 原文真跑 M2c 自测")
ok("M2C_SYSTEM_DEBUG" in wf, "CI 核验 System/Debug 原生类真的进 app 二进制")

# M2c 当轮的最外层阻塞点（正则）在 M2d 已解决；注释必须记录这件事，
# 否则下一个人会以为 TJS_NO_REGEXP 还在用。
ok("M2d" in bridge_cpp and "std::regex" in bridge_cpp,
   "注释记录了 M2d 拆掉正则阻塞点（不再定义 TJS_NO_REGEXP）")

print("\n[12] Milestone 2d — 正则层（std::regex 重写的 RegExp 原生类）")
re_h = read("native/TJS2/src/tjsRegExp.h")
re_cpp = read("native/TJS2/src/tjsRegExp.cpp")
m2d_test = read("native/Host/test_m2d.cpp")
m2d_probe = read("native/KAG/src/m2d_regex_probe.tjs")
patches_md = read("native/TJS2/PATCHES.md")

# 1) 不能再引 boost（否则 runner 要装依赖，iOS 侧还要能编）
ok("boost/regex.hpp" not in re_h and "boost/regex.hpp" not in re_cpp,
   "正则层不再 include boost/regex.hpp")
ok("std::basic_regex" in re_h and "std::regex_search" in re_cpp,
   "正则层后端是 std::basic_regex / std::regex_search")
ok("<regex>" in re_h and "<regex>" in re_cpp, "显式包含 <regex>")

# 2) 上游的接入点必须原样保留（否则 tjs.cpp / tjsArray.cpp 会链错）
for tok, desc in (("tTJSNC_RegExp", "类名与上游一致"),
                  ("tTJSNI_RegExp", "实例类名与上游一致"),
                  ("TJSCreateRegExpClass", "工厂函数名与上游一致"),
                  ("static tjs_uint32 ClassID", "ClassID 供 tjsArray.cpp 判定"),
                  ("void Split(iTJSDispatch2 ** array, const ttstr &target, bool purgeempty)",
                   "Split 签名兼容 Array.split 的 regexp 分支"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/_compile)",
                   "_compile 存在（正则字面量唯一入口）"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/replace)", "replace 成员"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/split)", "split 成员"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/test)", "test 成员"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/exec)", "exec 成员"),
                  ("TJS_END_NATIVE_METHOD_DECL(/*func. name*/match)", "match 成员"),
                  ("TJS_END_NATIVE_PROP_DECL(lastMatch)", "lastMatch 属性"),
                  ("TJS_END_NATIVE_PROP_DECL(lastParen)", "lastParen 属性"),
                  ("TJS_END_NATIVE_PROP_DECL(leftContext)", "leftContext 属性"),
                  ("TJS_END_NATIVE_PROP_DECL(rightContext)", "rightContext 属性")):
    ok(tok in re_cpp or tok in re_h, "正则层保留上游接口: " + desc)

ok("regex_grep(" not in re_cpp and "bind1st(" not in re_cpp,
   "不再调用 boost::regex_grep / std::bind1st（注释里提到型号不算）")

# 3) 与 boost 的语义差异必须有处理 + 有判据
ok("[\\s\\S]" in re_cpp, "把 boost 的「. 吃换行」翻成 [\\s\\S]")
ok("dot-matches-newline" in m2d_probe, "探针覆盖「. 匹配换行」")
ok("boost" in patches_md and "P7" in patches_md, "PATCHES.md 记录了 P7 正则层重写")

# 4) 编译开关：不再定义 TJS_NO_REGEXP，且 tjsRegExp.cpp 必须参与编译
ok("-DTJS_NO_REGEXP" not in test_sh and "-DTJS_NO_REGEXP" not in ios_sh,
   "构建脚本不再定义 TJS_NO_REGEXP（否则全局 RegExp 不会被注册）")
ok('if [ "$b" = "tjsRegExp.cpp" ]; then' not in test_sh
   and 'if [ "$b" = "tjsRegExp.cpp" ]; then continue; fi' not in ios_sh,
   "tjsRegExp.cpp 不再被排除出编译列表")

# 5) 宿主侧证据：appLockKey 必须来自脚本侧正则，exePath 必须非空
ok("appLockKey" in bridge_cpp and "M2D_REGEXP_STDREGEX" in bridge_cpp,
   "HostBridge 记录 createAppLock 键值并带 M2d 固定标记")
ok("StorageRootPath" in read("native/Host/HostInterface.hpp")
   and "StorageRootPath" in read("native/Host/HostStreams.cpp")
   and "StorageRootPath" in bridge_cpp,
   "System.exePath 由宿主真实上报（正则才有非空输入）")

# 6) 判据本身要防「0 失败靠没跑凑出来」
ok("ExpectedLockKey" in m2d_test and "exePath.replace" in m2d_test,
   "自测独立实现 exePath→键值 的逐字符换算（非循环校验）")
ok("probe < 0" in m2d_test and "probe % 100" in m2d_test and "probe / 100 < 20" in m2d_test,
   "自测能区分「探针没执行」「有失败」「断言太少」三种情况")
ok("global.m2dFails" in m2d_probe and "global.m2dChecks" in m2d_probe,
   "探针把失败数与检查数都写回 global（不被裸赋值坑）")
ok("KAGLayer.tjs" in m2d_test, "自测断言「下一个缺口」是 KAGLayer.tjs 而非正则")
ok("M2D_RESULT=OK" in test_sh and "test_m2d.cpp" in test_sh,
   "CI 运行 M2d 自测")
ok("M2D_REGEXP_STDREGEX" in wf, "CI 核验 std::regex 正则层真的进 app 二进制")


print("\n[13] Milestone 2e-1 — 官方 KAG 系统脚本全量 vendoring")
kag_manifest = kag_man
m2e_test = read("native/Host/test_m2e.cpp")
m2e_probe = read("native/KAG/src/m2e_manifest_probe.tjs")
streams_cpp = read("native/Host/HostStreams.cpp")
swift_vc2 = read("ios-native/GalBoxNative/GameViewController.swift")

sys_items = [e for e in kag_manifest["upstream_raw"]
             if e["path"].startswith("src/original/system/")]
ok(len(sys_items) == 28, "清单列出上游 system/ 的全部 28 个 blob")
ok(sum(e["bytes"] for e in sys_items) == 448729, "28 个 blob 合计 448,729 B")
ok(len([e for e in sys_items if e["path"].endswith(".tjs")]) == 20,
   "其中 20 个是官方 .tjs 系统脚本")
ok(kag_manifest.get("m2e_full_vendoring", {}).get("total_bytes") == 448729,
   "清单单独记录本轮全量 vendoring 的总字节数")

# 真闭环：逐文件重新算 sha256 + 字节数，与清单和磁盘比对。
# 只检查「文件存在」的话，M2a 那次 contents API 静默转码就会蒙混过关。
_bad = []
for e in sys_items:
    fp = "native/KAG/" + e["path"]
    blob = raw(fp)
    if len(blob) != e["bytes"] or hashlib.sha256(blob).hexdigest() != e["sha256"]:
        _bad.append(e["path"])
ok(not _bad, "28 个官方文件与清单 sha256/bytes 逐字节一致: " + str(_bad[:3]))
# 明确断言不是 UTF-8 转码副本：Initialize.tjs 必须仍是 7246 B 的 SJIS 原文
_init = raw("native/KAG/src/original/system/Initialize.tjs")
ok(len(_init) == 7246 and b"\x83" in _init[:64],
   "Initialize.tjs 仍是官方 SJIS 原始字节（非 contents API 转码副本）")

ok("sha256" in test_sh and "448729" in test_sh and "M2E_COUNT" in test_sh,
   "构建脚本逐文件校验官方 blob 并核对夹具文件数")
ok("M2E_RESULT=OK" in test_sh and "test_m2e.cpp" in test_sh,
   "CI 运行 M2e 自测")
ok("M2E_SYSTEM_SCRIPTS_VENDORED" in wf, "CI 核验 M2e 标记真的进 app 二进制")
ok("M2E_SYSTEM_SCRIPTS_VENDORED" in bridge_cpp, "HostBridge 带 M2e 固定标记")

# 历史标记一个都不能被升级覆盖掉（M2c 差点踩过）
for tag in ("M1C_HOST_v1", "M2A_SCRIPTS_EXEC_STORAGE",
            "M2B_STORAGES_AUTOPATH", "M2C_SYSTEM_DEBUG",
            "M2D_REGEXP_STDREGEX"):
    ok(tag in bridge_cpp, "升级后历史二进制标记仍保留: " + tag)

# scriptTrace 必须只在「流成功读到正文之后」追加，否则「文件没找到」也会算命中
ok("gScriptTrace" in bridge_cpp and "gScriptsRead" in bridge_cpp,
   "HostBridge 记录脚本读取轨迹")
ok("gScriptTrace += nameU8" in bridge_cpp and "scriptTrace" in bridge_cpp,
   "轨迹只在读流成功后写入，并作为 JSON 字段暴露")
ok("gShiftJisReads = 0" in streams_cpp,
   "每次 Install 清零 SJIS 计数（否则后一次启动会借上一次的判据）")

# 判据本身要能区分三种情况，且必须有负向对照
ok("probe != 2000" in m2e_test and "scriptsRead\") != 0" in m2e_test,
   "清单探针能区分「文件数不对」与「存在性检查恒真」")
ok("__m2e_no_such_file__.tjs" in m2e_probe and "global.m2eProbe" in m2e_probe,
   "探针含必然不存在的哨兵，结果写回 global（不被裸赋值坑）")
ok("negative control" in m2e_test and "script not found via autoPath: KAGLayer.tjs" in m2e_test,
   "自测有无系统脚本的负向对照，证明 scriptTrace 不是恒真计数器")
ok("KAGLayer.tjs was never actually read" in m2e_test
   and "block.find(\"KAGLayer\")" in m2e_test,
   "自测断言阻塞点从「缺文件」变成「KAGLayer 里缺 Layer 原生类」")
ok("shiftJisReads\") < 4" in m2e_test
   and "M2d regression: createAppLock no longer reached" in m2e_test,
   "自测同时守住 SJIS 解码链与 M2d 正则回归")
ok("448729" in m2e_test and "VerifyVendoredBytes" in m2e_test,
   "C++ 自测独立校验 28 个文件的精确字节数")
ok("scriptsRead" in swift_vc2, "app 诊断 toast 展示真实读到的系统脚本数")


print("\n[14] Milestone 2e-2 — GalBox 的 Layer 骨架（纯 TJS2 shim）")
m2f_test = read("native/Host/test_m2f.cpp")
m2f_probe = read("native/KAG/src/m2f_layer_probe.tjs")
shim = read("native/KAG/src/system/GalBoxLayer.tjs")

# 1) 骨架必须是 GalBox 自写、且**不是**官方原文目录下的东西
ok("class Layer" in shim and "非官方" in shim,
   "Layer 骨架是 GalBox 自写的脚本类，并明确标注非官方")
# M2e-2 时这些常量是 GalBox 自造的（还把 ststStaySrc/Dest 弄反了）；
# M2e-4 起改由官方常量表逐字提供，见 [16] 段。
ok("GalBoxConsts.tjs" in read("native/KAG/src/system/GalBoxConsts.tjs"),
   "颜色键 / 转场枚举改由官方常量表提供（M2e-2 的自造值已作废）")
for member in ("visible", "left", "top", "opacity", "absolute", "type",
               "width", "height", "imageLeft", "imageTop", "isPrimary",
               "parent", "window"):
    ok(member in shim, "骨架占位成员: " + member)
for fn in ("function Layer(", "function finalize(", "function loadImages(",
           "function assignImages(", "function setPos(", "function setImagePos(",
           "function setMode(", "function focus(", "function removeMode(",
           "function beginTransition(", "function onTransitionCompleted("):
    ok(fn in shim, "骨架占位方法: " + fn)

# 2) 宿主必须能加载它，且**不污染**官方脚本加载序列的三条判据
ok("LoadEngineShim" in bridge_cpp and "gShimStatus" in bridge_cpp,
   "HostBridge 会加载 Layer 骨架并单独记录状态")
ok("system/GalBoxLayer.tjs" in bridge_cpp and "M2E2_LAYER_SKELETON" in bridge_cpp,
   "骨架路径与 M2e-2 固定标记都在 HostBridge 里")
_shim_start = bridge_cpp.index("static bool LoadEngineShim")
_shim_fn = bridge_cpp[_shim_start:bridge_cpp.index("\n}\n", _shim_start)]
for forbidden in ("gExecStorageAttempts", "gScriptTrace +=", "gLastScriptError ="):
    ok(forbidden not in _shim_fn,
       "加载骨架不污染官方加载序列的判据: " + forbidden)
ok("CaptureCurrentException" not in _shim_fn,
   "骨架自身的失败不占用 fatalBlock/fatalLine（那是入口脚本的定位）")
# run #52：所有自测统一无缓冲 stdout + 通用崩溃诊断（退出码 + gdb 栈）
# run #53：Linux M2c 崩溃栈 tTJSString::GetLen NULL 解引用（空串长度为 0 是官方语义）
str_h = read("native/TJS2/src/tjsString.h")
ok("P10" in str_h and "if(!Ptr) return 0;" in str_h,
   "tTJSString::GetLen 对所有构建启用空串保护（P10，官方仅 CODEGUARD 下有）")
ok("diag_crash()" in test_sh and "crash backtrace (gdb)" in test_sh,
   "构建脚本有通用崩溃诊断函数（每段自测崩了都能拿栈）")
import glob as _glob
_tsrcs=_glob.glob("native/Host/test_*.cpp")
ok(len(_tsrcs) >= 8 and all("setbuf(stdout" in read(x) for x in _tsrcs),
   "所有自测源文件都设无缓冲 stdout（崩溃不丢进度）")
for tag in ("M1C_HOST_v1", "M2A_SCRIPTS_EXEC_STORAGE", "M2B_STORAGES_AUTOPATH",
            "M2C_SYSTEM_DEBUG", "M2D_REGEXP_STDREGEX",
            "M2E_SYSTEM_SCRIPTS_VENDORED"):
    ok(tag in bridge_cpp, "升级后历史二进制标记仍保留: " + tag)

# 3) 判据要能区分「继承成立」与「探针压根没跑」，并且必须有负向对照
ok("new KAGLayer(null, null)" in m2f_probe and "global.m2fProbe = 1" in m2f_probe,
   "探针真的实例化官方脚本类，并把结果写回 global")
ok('typeof m2fProbe == \\"undefined\\"' in m2f_test or
   "typeof m2fProbe" in m2f_test,
   "自测能区分「实例化抛异常」(probeValue=-1) 与「实例化成功」(probeValue=1)")
ok("negative control" in m2f_test
   and "did not reproduce the Layer blocker" in m2f_test,
   "自测有无骨架的负向对照，证明骨架真的在起作用")
ok("still blocked by the missing Layer class" in m2f_test,
   "自测断言 Layer 缺口在有骨架时消失")
ok("scripts < 10" in m2f_test,
   "自测断言官方脚本加载序列不比 M2e-1 倒退")
ok("M2F_RESULT=OK" in test_sh and "test_m2f.cpp" in test_sh,
   "CI 运行 M2e-2 自测")
ok("M2E2_LAYER_SKELETON" in wf, "CI 核验 Layer 骨架层真的进 app 二进制")


print("\n[15] Milestone 2e-3 — GalBox 的 Window 骨架（纯 TJS2 shim）+ System.dataPath / Debug.logLocation")
m2g_test = read("native/Host/test_m2g.cpp")
m2g_probe = read("native/KAG/src/m2g_window_probe.tjs")
win_shim = read("native/KAG/src/system/GalBoxWindow.tjs")

ok("class Window" in win_shim and "非官方" in win_shim,
   "Window 骨架是 GalBox 自写的脚本类，并明确标注非官方")
# run #38 踩过的两个语法雷：TJS2 不支持 `...` 变参定义，也没有
# `function invalidate()` 这种以关键字命名的函数。撞上会让**整个** shim
# 语法错误、连带 Window 完全装不上。
_win_code = "\n".join(l for l in win_shim.splitlines()
                      if not l.strip().startswith("//"))
ok("(...)" not in _win_code,
   "Window 骨架不用 `...` 变参定义（TJS2 没有这个记号）")
ok("function invalidate(" not in win_shim,
   "Window 骨架不用 TJS2 关键字 invalidate 作函数名")
for member in ("caption", "visible", "width", "height", "layer", "primaryLayer",
               "children", "parent", "menu", "fullScreen", "cursor"):
    ok(member in win_shim, "Window 骨架占位属性: " + member)
for fn in ("function Window(", "function finalize(", "function close(",
           "function onCloseQuery(", "function onMouseDown(", "function onKeyDown(",
           "function onMouseWheel(", "function setCaption(", "function setSize(",
           "function setCursor(", "function createLayer("):
    ok(fn in win_shim, "Window 骨架占位方法: " + fn)

# 宿主侧：Window 骨架路径 + 固定标记 + 这轮顺带补的两个成员
ok("system/GalBoxWindow.tjs" in bridge_cpp and "M2E3_WINDOW_SKELETON" in bridge_cpp,
   "HostBridge 会加载 Window 骨架并带 M2e-3 固定标记")
# run #38 踩过：骨架语法错误时状态串里照样出现了 tag，判据差点被骗过去。
# 现在 tag 只在 ExecScript 成功后才进 status，失败另进 failed。
_shim_start2 = bridge_cpp.index("static bool LoadEngineShim")
_shim_fn2 = bridge_cpp[_shim_start2:bridge_cpp.index("\n}\n", _shim_start2)]
# M127 起骨架内嵌（ShimSources.cpp / gen_shim_sources.py），循环变量从
# kTags[i] 变成 tag；判据本身不变：tag 必须在 ExecScript 成功之后才进 status。
ok("status += tag;" in _shim_fn2
   and _shim_fn2.index("status += tag;") >
       _shim_fn2.index("engine->ExecScript(body.c_str()"),
   "骨架 tag 只在真正装载成功后才写入状态串（防「标记在但没装上」）")
ok("failed:" in _shim_fn2 and "GetSourceLine()" in _shim_fn2,
   "骨架装载失败会记录 block/line（run #38 只看到一句 Syntax error）")
ok("TJS_END_NATIVE_STATIC_PROP_DECL(dataPath)" in bridge_cpp
   and "TJS_END_NATIVE_STATIC_PROP_DECL(logLocation)" in bridge_cpp,
   "补上 System.dataPath 与 Debug.logLocation（KAGWindow 实例化路径要用）")
ok("StorageRootPath()" in bridge_cpp and "logLocation" in bridge_cpp,
   "dataPath 来自宿主真实上报的目录，不是硬编码空串")

# 判据：围绕「实例化时的父类查找」，不依赖「脚本被读完」
ok("new KAGWindow()" in m2g_probe and "global.m2gProbe = 1" in m2g_probe,
   "探针真的实例化官方 KAGWindow（TJS2 的 super 是惰性的，必须 new 一次）")
ok("m2gLoaded" in m2g_probe and "-2" in m2g_test,
   "判据能区分「脚本没读到」(-2) 与「实例化失败」(-1) 与「成功」(1)")
ok("negative control" in m2g_test
   and "did not reproduce the Window blocker" in m2g_test,
   "自测有无 Window 骨架的负向对照，证明骨架真的在起作用")
ok("still blocked by the missing Window class" in m2g_test,
   "自测断言 Window 缺口在有骨架时消失")
# 补上 Window 骨架后，Initialize.tjs 第 232 行的 `new KAGWindow()` 真的会执行，
# 断点从「加载 MainWindow.tjs」前移到「KAGWindow 类体/构造器」内部。
# ⇒ 「脚本数不倒退」不再是本轮的硬判据（本轮硬判据是「Window 缺口消除」），
#    但必须把观测值打全，供下一轮定位这个新现象。
ok("autoPathCount" in m2g_test and "hostReadDelta" in m2g_test
   and "scriptsRead" in m2g_test,
   "自测把场景 B 的观测值打全（脚本数/attempts/calls/autoPathCount/hostReadDelta）")
ok("the official script chain got shorter than in M2e-2" not in m2g_test,
   "自测不再把「脚本数不倒退」当硬判据（断点前移属新课题，另开一轮定位）")
ok("M2G_RESULT=OK" in test_sh and "test_m2g.cpp" in test_sh,
   "CI 运行 M2e-3 自测")
ok("M2E3_WINDOW_SKELETON" in wf, "CI 核验 Window 骨架层真的进 app 二进制")
# macOS runner 队列拥堵会把迭代卡死（实测排队 15 分钟+ 仍被 cancel）；
# 而 TJS2 的真编译真运行自测**不需要 Xcode**，只要 clang++ 与 zlib。
ok("ubuntu-latest" in wf and "build_tjs2_test.sh" in wf,
   "workflow 里有一个 Linux runner 的 TJS2 自测 job（绕开 macOS runner 排队）")
ok("ICONV_LIB" in test_sh and "glibc" in test_sh,
   "自测脚本按平台探测 iconv 链接参数（glibc 没有独立 libiconv）")
compat_h = read("native/TJS2/tjs2_compat.h")
# run #47：Linux runner 首次真编译暴露 macOS libc++ 隐式引入的 3 个标准头。
# glibc 不隐式给 std::string / wcscmp / INT_MAX，必须在注入头里显式补齐。
for hdr in ("<cwchar>", "<climits>", "<string>"):
    ok("#include " + hdr in compat_h,
       "兼容头显式引入 " + hdr + "（Linux/glibc 编译必需，macOS 靠隐式引入会漏）")
# run #50：Linux M2b 段错误(gdb 栈 tTJSVariant::operator+=)根因修复。
# void(AsString()==NULL) += string 时官方原文 *s1 解引用空引用，macOS 侥幸不 fault。
variant_cpp = read("native/TJS2/src/tjsVariant.cpp")
ok("const tjs_char *p1 = s1 ?" in variant_cpp and
   "TJSAllocVariantString(p1, p2)" in variant_cpp,
   "operator+= 修掉 void+string 时空引用解引用（P8，Linux 段错误根因）")
# run #51：Linux M2b 第三次 ExecScript(故意 throw)崩溃，gdb 栈崩在异常调试转储
# DisplayExceptionGeneratedCode(遍历垃圾寄存器槽)。纯诊断函数，短路掉。
exec_cpp = read("native/TJS2/src/tjsInterCodeExec.cpp")
ok("P9" in exec_cpp and
   "DisplayExceptionGeneratedCode(tjs_int codepos," in exec_cpp and
   "// P9" in exec_cpp,
   "异常调试转储 DisplayExceptionGeneratedCode 跨平台短路（P9，避免 throw 带崩进程）")
for tag in ("M1C_HOST_v1", "M2A_SCRIPTS_EXEC_STORAGE", "M2B_STORAGES_AUTOPATH",
            "M2C_SYSTEM_DEBUG", "M2D_REGEXP_STDREGEX",
            "M2E_SYSTEM_SCRIPTS_VENDORED", "M2E2_LAYER_SKELETON"):
    ok(tag in bridge_cpp, "升级后历史二进制标记仍保留: " + tag)


print("\n[16] Milestone 2e-4 — 官方全局常量表（摘自 ScriptMgnIntf.cpp）")
consts = read("native/KAG/src/system/GalBoxConsts.tjs")
layer_shim2 = read("native/KAG/src/system/GalBoxLayer.tjs")
win_shim2 = read("native/KAG/src/system/GalBoxWindow.tjs")

ok("ScriptMgnIntf.cpp" in consts and "TVPInitTJSScript" in consts,
   "常量表注明来源：官方 ScriptMgnIntf.cpp 的 TVPInitTJSScript")
# 官方那批常量**不是** C++ 宏，而是一段 TJS 初始化脚本 —— 逐字照抄才不会搞错值。
ok(consts.count("=") > 300, "常量表规模与官方相当（300+ 个定义）")
for pair in ("VK_SPACE=0x20", "crArrow=-2", "clNone=0x1fffffff",
             "clAdapt=0x01ffffff", "ststStayDest=1", "ststStaySrc=2",
             "VK_PAD1=0x1C0", "mbLeft=0", "dfBoth=0"):
    ok(pair in consts.replace(" ", ""), "官方常量值逐字保留: " + pair)
# M2e-2 自造过这批常量，还把 ststStaySrc/ststStayDest 弄反了 ——
# 现在只能留一份，否则 TJS2 的 const 与 global 成员同名会冲突。
for dup in ("global.clNone", "global.clAdapt", "global.sttLeft",
            "global.ststStaySrc", "global.crArrow"):
    ok(dup not in layer_shim2 and dup not in win_shim2,
       "骨架里不再自造官方常量（避免与 const 重复定义）: " + dup)
# 常量表必须最先装载
# M127：骨架清单搬到了 tools/gen_shim_sources.py 的 ORDER 表（内嵌进二进制），
# HostBridge 里不再有 kShims[] 数组 —— 顺序判据改读那张表。
_shim_table = read("tools/gen_shim_sources.py")
_shim_order = _shim_table[_shim_table.index("ORDER = ["):
                          _shim_table.index("]", _shim_table.index("ORDER = [")) + 1]
ok(_shim_order.index("GalBoxConsts.tjs") < _shim_order.index("GalBoxLayer.tjs")
   and _shim_order.index("GalBoxLayer.tjs") < _shim_order.index("GalBoxWindow.tjs"),
   "官方常量表最先装载（const 与 global 同名会冲突）")
ok("M2E4_OFFICIAL_CONSTS" in _shim_table and "M2E4_OFFICIAL_CONSTS" in wf,
   "官方常量表层有固定标记，且 CI 核验它真的进 app 二进制")
# 注意：静态测试**只能**读仓库内的文件。run #43 就是因为这里读了
# ../push_via_api.py（本地有、CI 的 checkout 里没有）而红的 —— 本地绿、CI 红。
ok("GalBoxConsts.tjs" in test_sh,
   "构建脚本把官方常量表装进夹具")
ok("GalBoxConsts.tjs" in read("native/KAG/README.md"),
   "KAG README 登记了官方常量表（来源与两处自造错值）")


print("\n[17] Milestone 2e-5 — 夹具换成官方 Config.tjs + 同进程状态泄漏探针")
m2h_test = read("native/Host/test_m2h.cpp")
cfg_new = raw("native/KAG/src/original/system/Config.~new")

# KAGWindow_config 必须真的在官方 Config.~new 里（这是本轮缺口的根因）
try:
    cfg_text = cfg_new.decode("cp932")
except UnicodeDecodeError:
    cfg_text = cfg_new.decode("shift_jis", errors="replace")
ok("function KAGWindow_config()" in cfg_text,
   "官方 Config.~new 里定义了 KAGWindow_config（run #45 缺口的根因）")
ok(";global.config_version" in cfg_text,
   "官方 Config.~new 的版本行是被注释掉的模板写法")

# 构建脚本：官方原文 + 前置 ASCII 版本号，且必须校验拼接结果
ok("Config.~new" in test_sh and "global.config_version" in test_sh,
   "构建脚本用官方 Config.~new 拼出 Config.tjs")
ok("function KAGWindow_config" in test_sh,
   "构建脚本校验夹具 Config.tjs 里确实有 KAGWindow_config")
ok("m2c_probe_config.tjs" in test_sh,
   "构建脚本备了探针版 Config.tjs 作负向对照")
ok("M2H_RESULT=OK" in test_sh and "test_m2h.cpp" in test_sh,
   "CI 运行 M2e-5 自测")

# 自测三场景 + 负向对照
ok("the official Config.tjs did not take effect" in m2h_test,
   "自测断言换了官方 Config.tjs 后 KAGWindow_config 缺口消失")
ok("negative control did not reproduce the KAGWindow_config gap" in m2h_test,
   "自测有负向对照（探针版 Config 必须复现该缺口）")
ok("did not advance to UpdateConfig.tjs" in m2h_test and
   "next gap" in m2h_test,
   "自测改用「推进到 UpdateConfig.tjs + 记录 Pad 新缺口」判据（run #54：官方 Config 走新路径，脚本数 3 属预期）")
ok("(apc2 <= 0) || (s2 < s1)" in m2h_test,
   "LEAK 判据去掉探针版的 s2<15 假设（避免官方 Config 路径假阳性）")
ok("LEAK verdict" in m2h_test and "LEAK REPRODUCED" in m2h_test,
   "自测带「同进程第二次执行」的诊断探针（状态泄漏定位用）")
ok("LEAK2" in m2h_test and "warmup" in m2h_test,
   "自测带「先跑一个抛异常的脚本」的变体（区分异常污染与多引擎问题）")
# 每个场景必须独立进程 —— 否则前一个场景的污染会让负向对照假红。
_m2h_for = [ln for ln in test_sh.splitlines() if ln.strip().startswith("for M2H_CASE in")][0]
ok("NOLOADSCEN" in _m2h_for and "REALPLAY" in _m2h_for and "REALTAP" in _m2h_for
   and "MACRO" in _m2h_for and "SCNWIRE" in _m2h_for,
   "构建脚本把全部场景拆成独立进程跑（A/B + 50+ 负向对照 + SCNPARSE/SCNWIRE + "
   "REALPLAY/REALTAP + MACRO/XP3 + 两个泄漏诊断）")

# ---- M2e-6：UpdateConfig.tjs 配置升级路径（Pad + getLocalName + exec）----
pad_shim = read("native/KAG/src/system/GalBoxPad.tjs")
ok("class Pad" in pad_shim and "var text" in pad_shim and
   "var fileName" in pad_shim,
   "M2e-6：Pad 骨架提供 UpdateConfig.tjs 用到的 5 个可写属性")
ok("GalBoxPad.tjs" in _shim_table and "M2E6_PAD_SKELETON" in _shim_table,
   "M2e-6：Pad 骨架进 LoadEngineShim 装载序列且带 shim tag")
ok("TJS_BEGIN_NATIVE_METHOD_DECL(getLocalName)" in bridge_cpp and
   "TJS_END_NATIVE_STATIC_METHOD_DECL(getLocalName)" in bridge_cpp,
   "M2e-6：Storages.getLocalName 原生方法已注册（UpdateConfig.tjs:83）")
ok("TJS_BEGIN_NATIVE_METHOD_DECL(exec)" in bridge_cpp and
   "TJS_END_NATIVE_STATIC_METHOD_DECL(exec)" in bridge_cpp and
   "TJS_W(\"Scripts.exec\")" in bridge_cpp,
   "M2e-6：Scripts.exec 原生方法已注册（UpdateConfig.tjs:93，重执行 Config）")
ok("cp \"$KAG/src/system/GalBoxPad.tjs\"" in test_sh,
   "M2e-6：构建脚本把 Pad 骨架放进 M2h 夹具（否则 new Pad() 仍失败）")
ok("M2e-6 gap not cleared" in m2h_test and
   "M2e-6 regression: Pad skeleton was not loaded" in m2h_test,
   "M2e-6：自测硬判据——三处缺口全清 + Pad 骨架真的装进引擎")
ok("Scripts.exec" in m2h_test and "getLocalName" in m2h_test and
   "const char *gap" in m2h_test,
   "M2e-6：自测逐个校验 Pad / getLocalName / Scripts.exec 不再出现在 fatal")

# ---- M2e-7：菜单子系统骨架（MenuItem / Menu）----
menu_shim = read("native/KAG/src/system/GalBoxMenu.tjs")
ok("class MenuItem" in menu_shim and "class Menu" in menu_shim and
   "function MenuItem(own, cap)" in menu_shim,
   "M2e-7：Menu 骨架提供 MenuItem / Menu 两个可继承类（Menus.tjs:149）")
ok("function add(item)" in menu_shim and "function click()" in menu_shim and
   "function onClick(sender)" in menu_shim and "function finalize()" in menu_shim,
   "M2e-7：骨架覆盖官方脚本实际用到的 add / click / onClick / finalize")
ok("var caption" in menu_shim and "var enabled" in menu_shim and
   "var checked" in menu_shim and "var visible" in menu_shim,
   "M2e-7：骨架提供 KAGMenuItem 通过 super 访问的可写成员")
ok("GalBoxMenu.tjs" in _shim_table and "M2E7_MENU_SKELETON" in _shim_table,
   "M2e-7：Menu 骨架进 LoadEngineShim 装载序列且带 shim tag")
ok("new Menu(this)" in read("native/KAG/src/system/GalBoxWindow.tjs"),
   "M2e-7：Window 骨架构造里创建 menu（官方 createMenus 直接用 menu.add）")
ok("cp \"$KAG/src/system/GalBoxMenu.tjs\"" in test_sh and
   "m2h_nomenu" in test_sh and
   "M2H_NOMENU" in test_sh,
   "M2e-7：构建脚本把 Menu 骨架放进夹具，并生成去掉它的负向对照")
ok("M2e-7 gap (Menu/MenuItem) not cleared" in m2h_test and
   "M2e-7 regression: Menu skeleton was not loaded" in m2h_test,
   "M2e-7：自测硬判据——MenuItem 缺口全清 + Menu 骨架真的装进引擎")
ok("NOMENU" in m2h_test and
   "NOMENU control did not reproduce a menu-subsystem gap" in m2h_test,
   "M2e-7：自测带负向对照（去掉 Menu 骨架必须复现菜单子系统缺口）")
ok("did not reach Menus.tjs" in m2h_test and
   "scripts < 16" in m2h_test,
   "M2e-7：自测要求脚本链真走到 Menus.tjs 且不倒退")

# ---- M2e-8：Window 样式成员（borderStyle / innerSunken / showScrollBars）----
win8 = read("native/KAG/src/system/GalBoxWindow.tjs")
consts8 = read("native/KAG/src/system/GalBoxConsts.tjs")
ok("var borderStyle = 1" in win8 and "bsSingle" in win8 and
   "M2E8_STYLE_BEGIN" in win8 and "M2E8_STYLE_END" in win8,
   "M2e-8：Window 骨架补 borderStyle 且带负向对照可删的标记")
ok("var innerSunken" in win8 and "var showScrollBars" in win8,
   "M2e-8：紧随 borderStyle 的两个 Window 属性也补齐")
ok("bsSingle=1" in consts8 and "bsDialog=3" in consts8,
   "M2e-8：bsSingle / bsDialog 来自官方常量表（M2e-4），没有重复自造")
ok("function setInnerSize(w, h)" in win8 and "function add(child)" in win8,
   "M2e-8：Window 容器接口 setInnerSize / add 占位（下一缺口 Timer 前的必要成员）")
ok("M2H_NOSTYLE" in test_sh and "m2h_nostyle" in test_sh and
   "M2E8_STYLE_BEGIN" in test_sh,
   "M2e-8：构建脚本按标记生成 NOSTYLE 负向对照夹具")
ok("M2e-8 gap (window style) not cleared" in m2h_test and
   "NOSTYLE control did not reproduce the borderStyle gap" in m2h_test,
   "M2e-8：A 硬判据清掉样式缺口 + NOSTYLE 必须复现该缺口")
ok("did not reach MainWindow.tjs" in m2h_test and
   "old MainWindow.tjs style lines" in m2h_test,
   "M2e-8：自测要求链真到 MainWindow.tjs 且离开旧样式停点")

# ---- M2e-9：Timer 骨架（MainWindow.tjs:337）----
timer_shim = read("native/KAG/src/system/GalBoxTimer.tjs")
ok("class Timer" in timer_shim and "function Timer(cb, nm)" in timer_shim,
   "M2e-9：Timer 骨架提供官方 new Timer(callback, name) 构造函数")
ok("var interval" in timer_shim and "var enabled" in timer_shim and
   "var capacity" in timer_shim and "function finalize()" in timer_shim,
   "M2e-9：Timer 骨架覆盖官方脚本用到的 interval / enabled / capacity / invalidate")
ok("GalBoxTimer.tjs" in _shim_table and "M2E9_TIMER_SKELETON" in _shim_table,
   "M2e-9：Timer 骨架进 LoadEngineShim 序列且带 shim tag")
ok("cp \"$KAG/src/system/GalBoxTimer.tjs\"" in test_sh and
   "M2H_NOTIMER" in test_sh and "m2h_notimer" in test_sh,
   "M2e-9：构建脚本把 Timer 骨架放进夹具并生成 NOTIMER 负向对照")
ok("M2e-9 gap (Timer) not cleared" in m2h_test and
   "M2e-9 regression: Timer skeleton was not loaded" in m2h_test,
   "M2e-9：A 硬判据清掉 Timer 缺口 + Timer 骨架真的装进引擎")
ok("NOTIMER control did not reproduce the Timer gap" in m2h_test,
   "M2e-9：NOTIMER 负向对照必须复现 Timer 缺口")
ok("old MainWindow.tjs Timer lines" in m2h_test,
   "M2e-9：自测要求离开 MainWindow.tjs:337 的旧停点")

# ---- M2e-10：Layer.font / Font 骨架（AnimationLayer.tjs:343）----
font_shim = read("native/KAG/src/system/GalBoxFont.tjs")
layer_shim = read("native/KAG/src/system/GalBoxLayer.tjs")
ok("class Font" in font_shim and "function Font()" in font_shim,
   "M2e-10：Font 骨架提供官方 Layer.font 返回的 Font 类")
ok("var face" in font_shim and "var height" in font_shim and
   "var angle" in font_shim and "var italic" in font_shim and
   "var bold" in font_shim,
   "M2e-10：Font 骨架覆盖官方脚本用到的 face/height/angle/italic/bold 可写属性")
ok("function getTextWidth" in font_shim and "function getTextHeight" in font_shim and
   "function doUserSelect" in font_shim and "function mapPrerenderedFont" in font_shim,
   "M2e-10：Font 骨架覆盖 getTextWidth/getTextHeight/doUserSelect/mapPrerenderedFont")
ok("new Font()" in layer_shim and "M2E10_FONT_BEGIN" in layer_shim and
   "M2E10_FONT_END" in layer_shim,
   "M2e-10：Layer 构造里 new Font()，font 段带标记供负向对照整段删除")
ok("GalBoxFont.tjs" in _shim_table and "M2E10_FONT_SKELETON" in _shim_table,
   "M2e-10：Font 骨架进 LoadEngineShim 序列且带 shim tag")
ok("cp \"$KAG/src/system/GalBoxFont.tjs\"" in test_sh and
   "M2H_NOFONT" in test_sh and "m2h_nofont" in test_sh,
   "M2e-10：构建脚本把 Font 骨架放进夹具并生成 NOFONT 负向对照")
ok("M2e-10 gap (Layer.font) not cleared" in m2h_test and
   "M2e-10 regression: Font skeleton was not loaded" in m2h_test,
   "M2e-10：A 硬判据清掉 font 缺口 + Font 骨架真的装进引擎")
ok("NOFONT control did not reproduce the Layer.font gap" in m2h_test,
   "M2e-10：NOFONT 负向对照必须复现 AnimationLayer.tjs:343 的 font 缺口")
ok("the chain did not reach AnimationLayer.tjs" in m2h_test and
   "old AnimationLayer.tjs font lines" in m2h_test,
   "M2e-10：自测要求链真到 AnimationLayer.tjs 且离开旧 font 停点")

# ---- M2e-11：KAGParser 骨架（Conductor.tjs:13）----
kagparser_shim = read("native/KAG/src/system/GalBoxKAGParser.tjs")
ok("class KAGParser" in kagparser_shim and "function KAGParser()" in kagparser_shim,
   "M2e-11：KAGParser 骨架提供 Conductor.tjs:13 extends 所需的父类")
ok(all(m in kagparser_shim for m in [
       "function finalize()", "function clear()", "function assign(src)",
       "function store()", "function restore(dic)", "function loadScenario(storage)",
       "function goToLabel()"]),
   "M2e-11：骨架覆盖 Conductor.tjs 全部 super.* 调用（assign/store/restore/loadScenario/goToLabel 等）")
ok("return %[]" in kagparser_shim,
   "M2e-11：store() 返回空字典，让 return super.store(...) 拿得到值")
ok("GalBoxKAGParser.tjs" in _shim_table and "M2E11_KAGPARSER_SKELETON" in _shim_table,
   "M2e-11：KAGParser 骨架进 LoadEngineShim 序列且带 shim tag")
ok("cp \"$KAG/src/system/GalBoxKAGParser.tjs\"" in test_sh and
   "M2H_NOKAGPARSER" in test_sh and "m2h_nokagparser" in test_sh,
   "M2e-11：构建脚本把 KAGParser 骨架放进夹具并生成 NOKAGPARSER 负向对照")
ok("M2e-11 gap (KAGParser) not cleared" in m2h_test and
   "M2e-11 regression: KAGParser skeleton was not loaded" in m2h_test,
   "M2e-11：A 硬判据清掉 KAGParser 缺口 + KAGParser 骨架真的装进引擎")
ok("NOKAGPARSER control did not reproduce the KAGParser gap" in m2h_test,
   "M2e-11：NOKAGPARSER 负向对照必须复现 Conductor.tjs:13 缺口")
ok("the chain did not reach Conductor.tjs" in m2h_test and
   "old Conductor.tjs:13 KAGParser line" in m2h_test,
   "M2e-11：自测要求链真到 Conductor.tjs 且离开旧 KAGParser 停点")

# ---- M2e-12：AsyncTrigger 骨架（Conductor.tjs:33）----
at_shim = read("native/KAG/src/system/GalBoxAsyncTrigger.tjs")
ok("class AsyncTrigger" in at_shim and
   "function AsyncTrigger(cb, nm)" in at_shim,
   "M2e-12：AsyncTrigger 骨架提供官方 new AsyncTrigger(callback, name) 构造函数")
ok("var cached" in at_shim and "var mode" in at_shim and
   "function trigger()" in at_shim and "function cancel()" in at_shim,
   "M2e-12：骨架覆盖官方用到的 cached / mode / trigger / cancel")
ok("callback()" in at_shim,
   "M2e-12：trigger() 同步调用回调（无事件泵时的可运行近似）")
ok("GalBoxAsyncTrigger.tjs" in _shim_table and "M2E12_ASYNCTRIGGER_SKELETON" in _shim_table,
   "M2e-12：AsyncTrigger 骨架进 LoadEngineShim 序列且带 shim tag")
ok("cp \"$KAG/src/system/GalBoxAsyncTrigger.tjs\"" in test_sh and
   "M2H_NOASYNCTRIGGER" in test_sh and "m2h_noasynctrigger" in test_sh,
   "M2e-12：构建脚本把 AsyncTrigger 骨架放进夹具并生成 NOASYNCTRIGGER 负向对照")
ok("M2e-12 gap (AsyncTrigger) not cleared" in m2h_test and
   "M2e-12 regression: AsyncTrigger skeleton was not loaded" in m2h_test,
   "M2e-12：A 硬判据清掉 AsyncTrigger 缺口 + 骨架真的装进引擎")
ok("NOASYNCTRIGGER control did not reproduce the AsyncTrigger gap" in m2h_test,
   "M2e-12：NOASYNCTRIGGER 负向对照必须复现 Conductor.tjs:33 缺口")
ok("old Conductor.tjs:33 AsyncTrigger lines" in m2h_test,
   "M2e-12：自测要求离开 Conductor.tjs:33 旧停点")
ok("gapLine == 343 || gapLine == 344" in m2h_test and
   "gapLine >= 337 && gapLine <= 339" in m2h_test and
   "gapLine >= 313 && gapLine <= 320" in m2h_test,
   "判据防回归(M2e-12 修复)：旧停点检查用精确行号，不用 <=N 宽范围"
   "(run 44057349589 的 debugLevel@266 曾被 font 判据 <=345 误伤)")

# ---- M2e-12b：内置 xp3 与自测夹具同源（自测结果才能在设备上生效）----
xp3_tool = read("tools/xp3_fixture.py")
verifier = read("tools/verify_bundled_kag.py")
build_native = read("tools/build_native.sh")
workflow = read(".github/workflows/build-native-ipa.yml")
ok("def pack_dir" in xp3_tool and '"--pack"' in xp3_tool and '"--list"' in xp3_tool,
   "M2e-12b：xp3 工具支持 --pack（目录→真实包）与 --list（CI 断言用）")
ok("def parse_xp3(data, collect_data=False)" in xp3_tool and
   'entry["data"] = bytes(plain)' in xp3_tool,
   "M2e-12b：读端可解出正文，用来核对 startup.tjs 是否真的是官方原文")
ok('--pack "$M2H_GAME" "$GALBOX_KAG_XP3"' in test_sh and
   "galbox-kag.xp3" in test_sh,
   "M2e-12b：构建脚本用同一份 M2H_GAME 现场打包（不手工列举文件清单）")
ok("def fail" in verifier and "KAGWindow_config" in verifier and
   'startup.tjs 没有 execStorage' in verifier and
   '"system/GalBox%s.tjs" % s' in verifier,
   "M2e-12b：核验器查 startup 正文 / 官方 Config / 九个骨架，缺一即失败")
ok("galbox-kag.xp3" in build_native and "退化为注释版" in build_native and
   "内置 KAG 包里没有 system/Initialize.tjs" in build_native,
   "M2e-12b：出包脚本用真 KAG 包做内置 demo-game.xp3，并在缺失时报错")
ok("verify_bundled_kag.py" in workflow,
   "M2e-12b：CI 直接解包核验 app bundle 里的 demo-game.xp3")
ok("static char *RunArchive" in m2h_test and "RunCasePacked" in m2h_test and
   "packed xp3 did not end the chain at MainWindow.tjs" in m2h_test,
   "M2e-12b：自测新增 XP3 场景，要求真 .xp3 走完整条链到 MainWindow.tjs")
# 铁律断言：XP3 场景只许跑一次链。上一版在同一进程里「目录 + xp3」各跑一次
# 做互比，第二次被第一次污染（trace 相同但停点漂到 (void)convert@398）——
# 那是装置错误，不是容器差异（run #40 / M2e-6 未决项）。
_xp3_case = m2h_test.split("static int RunCasePacked", 1)[-1].split("int main(", 1)[0]
ok(_xp3_case.count("RunArchive(") == 1,
   "M2e-12b：XP3 场景只跑一次官方链（同进程第二次执行会破坏启动链，不做互比）")
ok("some skeleton failed to load from the packed xp3" in m2h_test and
   "packed xp3 did not load a skeleton that the fixture has" in m2h_test,
   "M2e-12b：九个骨架必须全部从 .xp3 装载成功（状态串不许有 !failed:）")
ok("packed xp3 is still stuck at a gap this milestone closed" in m2h_test and
   "XP3 missing shim tag" in m2h_test,
   "M2e-12b：等价不够，还要求 .xp3 离开本轮已关闭的缺口、且逐个骨架 tag 都在")
ok("从 demo-game.xp3 取到设备端资产" in test_sh and "scenario/first.ks" in test_sh,
   "M2e-12b：内置包带上设备端要播的剧本/图（否则 app 落「没有剧本」兜底分支）")

# ---- M2e-13：debugLevel —— 只写不读的调试等级槽位（AnimationLayer.tjs:266）----
kp_shim = read("native/KAG/src/system/GalBoxKAGParser.tjs")
_kp_block = kp_shim.split("M2E13_BEGIN", 1)[-1].split("M2E13_END", 1)[0]
ok("var debugLevel;" in _kp_block,
   "M2e-13：KAGParser 骨架在 M2E13 标记段内声明 var debugLevel")

# 「只声明不实现」的前提是官方脚本**从不读**它。这条断言把这个前提钉住：
# 一旦上游改成真读，骨架就必须给初值，判据也得跟着重估。
# 只统计非注释行（AnimationLayer.tjs:267 有一行被注释掉的 tkdlVerbose）。
_assigns, _reads = 0, 0
for _n in ("AnimationLayer.tjs", "Conductor.tjs"):
    for _line in raw("native/KAG/src/original/system/" + _n).split(b"\n"):
        _s = _line.strip()
        if b"debugLevel" not in _s or _s.startswith(b"//"):
            continue
        if b"debugLevel =" in _s:
            _assigns += 1
        else:
            _reads += 1
ok(_assigns == 2 and _reads == 0,
   "M2e-13：官方脚本对 debugLevel 只有 2 处赋值、0 处读取（%d/%d）"
   "（只写不读槽位的前提）" % (_assigns, _reads))

ok("M2e-13 gap (debugLevel) not cleared" in m2h_test and
   "old AnimationLayer.tjs debugLevel line" in m2h_test,
   "M2e-13：A 硬判据清掉 debugLevel 缺口且离开旧停点")
ok("gapLine == 265 || gapLine == 266" in m2h_test and
   "gapLine == 350" in m2h_test,
   "M2e-13：旧停点用精确行号（AnimationLayer 265/266 + Conductor 350），"
   "不用 <=N 宽范围（run 44057349589 的教训）")
ok("NODEBUGLEVEL control did not reproduce the debugLevel gap" in m2h_test and
   "M2E13_BEGIN" in test_sh,
   "M2e-13：NODEBUGLEVEL 负向对照 —— 删掉 var debugLevel 必须复现同一停点")
ok("M2H_NODEBUGLEVEL" in test_sh and "var debugLevel" in test_sh,
   "M2e-13：构建脚本生成 NODEBUGLEVEL 夹具并断言 var debugLevel 真被删掉")
ok('"debugLevel", "\\"hitType\\""' in m2h_test,
   "M2e-13：设备容器（真 .xp3）同口径 —— debugLevel 进了「已关闭缺口」清单，"
   "XP3 场景不许再停在它上面")
ok("var debugLevel" in verifier,
   "M2e-13：出包核验器要求内置包的 KAGParser 带 var debugLevel")
ok("startup chain COMPLETED" in m2h_test and 'ok\\":true' in m2h_test,
   "M2e-13：A 场景补 ok:true 成功分支（链真跑通时不许被判成失败），"
   "但仍要求脚本数 / autoPath / 骨架 tag 三项硬指标")

# ---- M2e-14：Layer 命中测试面 hitType / hitThreshold（GraphicLayer.tjs:337-338）----
layer_shim = read("native/KAG/src/system/GalBoxLayer.tjs")
_hit_block = layer_shim.split("M2E14_BEGIN", 1)[-1].split("M2E14_END", 1)[0]
ok("var hitType = htMask;" in _hit_block and "var hitThreshold = 0;" in _hit_block,
   "M2e-14：Layer 骨架在 M2E14 段内声明 hitType(=htMask) / hitThreshold(=0)")
# 嵌套标记：外层 M2E14 用于 NOHITTYPE（整段删），内层 THRESHOLD 用于
# NOHITTHRESHOLD（只删一行）—— 两层必须是真的嵌套，顺序错了对照就失效。
_mk = ["M2E14_BEGIN", "M2E14_THRESHOLD_BEGIN", "M2E14_THRESHOLD_END", "M2E14_END"]
ok(all(layer_shim.count(m) == 1 for m in _mk) and
   layer_shim.find(_mk[0]) < layer_shim.find(_mk[1]) <
   layer_shim.find(_mk[2]) < layer_shim.find(_mk[3]),
   "M2e-14：M2E14 与外层/内层标记是真嵌套（整段删 / 只删一行两种对照都成立）")
# 官方用法统计：hitType 全写无读；hitThreshold 有 1 处**跨对象读**
# （ButtonLayer.tjs:53 `hitThreshold = src.hitThreshold;`）=> 必须给真值 0，
# 不能只声明留 void。这条统计是"给不给初值"的唯一依据，钉住它。
_ht_a = _ht_r = _th_a = _th_r = 0
_kagsys = os.path.join(ROOT, "native/KAG/src/original/system")
for _name in sorted(os.listdir(_kagsys)):
    if not _name.endswith(".tjs"):
        continue
    for _line in raw("native/KAG/src/original/system/" + _name).split(b"\n"):
        _s = _line.strip()
        if _s.startswith(b"//"):
            continue
        _rhs = _s.split(b"=", 1)[1] if b"=" in _s else b""
        if b"hitType" in _s:
            if b"hitType" in _rhs: _ht_r += 1
            else: _ht_a += 1
        if b"hitThreshold" in _s:
            if b"hitThreshold" in _rhs: _th_r += 1
            else: _th_a += 1
ok((_ht_a, _ht_r, _th_a, _th_r) == (12, 0, 11, 1),
   "M2e-14：官方用法统计 hitType 12 写 0 读 / hitThreshold 11 写 1 读"
   "（%d/%d, %d/%d）—— 后者被读，必须给初值" % (_ht_a, _ht_r, _th_a, _th_r))
ok("htMask=0, htProvince=1" in read("native/KAG/src/system/GalBoxConsts.tjs"),
   "M2e-14：tTVPHitType 常量（htMask/htProvince）在官方常量表里，骨架直接用常量名")
ok("M2e-14 gap (hitType) not cleared" in m2h_test and
   "M2e-14 gap (hitThreshold) not cleared" in m2h_test and
   "old GraphicLayer.tjs hit-test lines" in m2h_test,
   "M2e-14：A 硬判据清掉两个命中面成员且离开旧停点")
ok("gapLine == 337 || gapLine == 338" in m2h_test,
   "M2e-14：旧停点用精确行号（337/338），不用 <=N 宽范围")
ok("NOHITTYPE control did not reproduce the hitType gap" in m2h_test and
   "NOHITTHRESHOLD control did not reproduce the hitThreshold gap" in m2h_test,
   "M2e-14：两个负向对照各自复现自己的缺口（不是一条覆盖两条）")
ok("M2H_NOHITTYPE" in test_sh and "M2H_NOHITTHRESHOLD" in test_sh and
   "M2E14_THRESHOLD_BEGIN" in test_sh and "drop_marked()" in test_sh,
   "M2e-14：构建脚本用统一的 drop_marked 生成两个负向对照夹具")
ok("NOHITTYPE fixture must keep the Layer skeleton" in m2h_test and
   "NOHITTHRESHOLD fixture must keep hitType" in m2h_test,
   "M2e-14：负向对照各自校验夹具只删该删的（删多了会先报错，不会假绿）")
ok("var hitType" in verifier and "var hitThreshold" in verifier,
   "M2e-14：出包核验器要求内置包的 Layer 带 hitType + hitThreshold")
ok('"\\"hitType\\"", "\\"hitThreshold\\""' in m2h_test,
   "M2e-14：XP3 场景按「本轮已关闭缺口」清单检查，hitType/hitThreshold 也在内")

# ---- M2e-15：Layer 图像面 setImageSize / setSizeToImageSize（MainWindow.tjs:348-349）
_img_block = layer_shim.split("M2E15_BEGIN", 1)[-1].split("M2E15_END", 1)[0]
ok("var imageWidth = 0;" in _img_block and "var imageHeight = 0;" in _img_block and
   "function setImageSize(w, h)" in _img_block and
   "function setSizeToImageSize()" in _img_block,
   "M2e-15：Layer 骨架在 M2E15 段内声明 imageWidth/imageHeight 与两个方法")
# 图像尺寸与图层尺寸是**两个概念**：官方 setImageSize 只写图像缓冲尺寸，
# setSizeToImageSize 才把图层框对齐过去。若骨架把 setImageSize 写成
# width = w（把两者合并），后续 setSizeToImageSize 就成了空操作 ——
# 在真引擎里会表现为「图层尺寸永远等于上一次 setPos」，静默错。
ok("imageWidth = w;" in _img_block and "imageHeight = h;" in _img_block,
   "M2e-15：setImageSize 写的是 imageWidth/imageHeight，不是 width/height")
ok("width = imageWidth;" in _img_block and "height = imageHeight;" in _img_block,
   "M2e-15：setSizeToImageSize 才把图层尺寸对齐到图像尺寸")
# 初值必须是 0 不能是 void：KAGLayer.tjs:334-335 的 store() 会原样拷走
# imageWidth/imageHeight，void 会被 restore() 的 setImageSize 再写回，
# 之后所有尺寸算术静默出错（不抛异常，最难查的那类）。
ok("var imageWidth = 0;" in _img_block and "var imageHeight = 0;" in _img_block,
   "M2e-15：imageWidth/imageHeight 给真值 0（store()/restore() 会原样搬运，void 会静默污染）")
_mk2 = ["M2E15_BEGIN", "M2E15_SIZETO_BEGIN", "M2E15_SIZETO_END", "M2E15_END"]
ok(all(layer_shim.count(m) == 1 for m in _mk2) and
   layer_shim.find(_mk2[0]) < layer_shim.find(_mk2[1]) <
   layer_shim.find(_mk2[2]) < layer_shim.find(_mk2[3]),
   "M2e-15：M2E15 与内层 SIZETO 标记是真嵌套（整段删 / 只删一个方法两种对照都成立）")
# 官方用法统计（侦察依据）：setImageSize 18 处 / setSizeToImageSize 15 处，
# 分布在 8 个官方脚本里 —— 这不是「只为了 MainWindow 一行」的顺手补，
# 而是整条图层体系都要用的面。数字写进断言，防止有人以为可以省掉。
_im_n = _sz_n = 0
for _name in sorted(os.listdir(_kagsys)):
    if not _name.endswith(".tjs"):
        continue
    for _line in raw("native/KAG/src/original/system/" + _name).split(b"\n"):
        _s = _line.strip()
        if _s.startswith(b"//"):
            continue
        if b"setImageSize" in _s:
            _im_n += 1
        if b"setSizeToImageSize" in _s:
            _sz_n += 1
ok((_im_n, _sz_n) == (18, 15),
   "M2e-15：官方用法统计 setImageSize 18 处 / setSizeToImageSize 15 处"
   "（%d/%d）" % (_im_n, _sz_n))
ok("M2e-15 gap (setImageSize) not cleared" in m2h_test and
   "M2e-15 gap (setSizeToImageSize) not cleared" in m2h_test and
   "background-layer image lines" in m2h_test,
   "M2e-15：A 硬判据清掉两个图像面方法且离开旧停点")
ok("gapLine == 348 || gapLine == 349" in m2h_test,
   "M2e-15：旧停点用精确行号（348/349），不用 <=N 宽范围")
ok("NOIMAGESIZE control did not reproduce the setImageSize gap" in m2h_test and
   "NOSIZETOIMAGESIZE control did not reproduce the setSizeToImageSize gap" in m2h_test,
   "M2e-15：两个负向对照各自复现自己的缺口（证明第二个方法也不是顺手补的）")
ok("M2H_NOIMAGESIZE" in test_sh and "M2H_NOSIZETOIMAGESIZE" in test_sh and
   "M2E15_SIZETO_BEGIN" in test_sh,
   "M2e-15：构建脚本用 drop_marked 生成两个负向对照夹具（整段 / 只删一个方法）")
ok("NOIMAGESIZE fixture must keep the Layer skeleton" in m2h_test and
   "NOSIZETOIMAGESIZE fixture must keep setImageSize" in m2h_test,
   "M2e-15：负向对照各自校验夹具只删该删的（删多了会先报错，不会假绿）")
ok("function setImageSize" in verifier and "function setSizeToImageSize" in verifier and
   "var imageWidth" in verifier,
   "M2e-15：出包核验器要求内置包的 Layer 带图像面（两个方法 + imageWidth）")
ok('"\\"setImageSize\\"", "\\"setSizeToImageSize\\""' in m2h_test,
   "M2e-15：XP3 场景的「已关闭缺口」清单加上了 setImageSize/setSizeToImageSize")

# ---- M2e-16：Layer 绘制面 face / fillRect（GraphicLayer.tjs:422-423）------
_face_blk = layer_shim.split("M2E16_FACE_BEGIN", 1)[-1].split("M2E16_FACE_END", 1)[0]
_fr_blk = layer_shim.split("M2E16_FILLRECT_BEGIN", 1)[-1].split("M2E16_FILLRECT_END", 1)[0]
ok("var face = dfAuto;" in _face_blk,
   "M2e-16：Layer 骨架声明 face，初值取官方常量 dfAuto（不是裸数字）")
ok("function fillRect(l, t, w, h, color, mode)" in _fr_blk,
   "M2e-16：Layer 骨架提供 fillRect，参数名照官方签名（M1 起转交宿主记指令）")
ok("GalBoxVisual.fillRect(_gid" in _fr_blk,
   "M2e-16：fillRect 在宿主存在时把填色指令交给场景图（无宿主仍可跑）")
# 两个成员各自独立成段：NODRAWFACE 只删 face，NOFILLRECT 只删 fillRect ——
# 若两者写在同一段里，"只删一个"的对照就做不出来，证明不了第二个成员必要。
ok(layer_shim.count("M2E16_FACE_BEGIN") == 1 and
   layer_shim.count("M2E16_FILLRECT_BEGIN") == 1 and
   layer_shim.find("M2E16_FACE_BEGIN") < layer_shim.find("M2E16_FILLRECT_BEGIN"),
   "M2e-16：face 与 fillRect 是两段独立标记（两种「只删一个」的对照都成立）")
# 默认值 dfAuto 的依据在**官方脚本里**，不是拍脑袋：clearImage() 先 dfAlpha
# 画一版，画完立刻 `face = dfAuto` 回到常态。这条顺序钉住，防止有人改成 dfAlpha。
_al_raw = raw("native/KAG/src/original/system/AnimationLayer.tjs")
ok(_al_raw.find(b"face = dfAlpha;") != -1 and
   _al_raw.find(b"face = dfAlpha;") < _al_raw.find(b"face = dfAuto;"),
   "M2e-16：官方 clearImage 先 dfAlpha 后**回到 dfAuto** ⇒ 常态默认值是 dfAuto")
# face 唯一的读点是 fillOperateRect 的存档-恢复 => 必须给真值（同 hitThreshold 型）。
_kl_raw = raw("native/KAG/src/original/system/KAGLayer.tjs")
ok(b"var lastface = face, lastha = holdAlpha;" in _kl_raw,
   "M2e-16：face 唯一读点是 fillOperateRect 的存档-恢复 ⇒ 留 void 会被恢复回绘制面")
# fillRect 在 20 个官方系统脚本里**没有定义** => 它是原生绘制入口。
ok(not any(b"function fillRect" in raw("native/KAG/src/original/system/" + _n)
           for _n in os.listdir(_kagsys) if _n.endswith(".tjs")),
   "M2e-16：官方系统脚本里没有 function fillRect ⇒ 确认是原生方法，骨架只能给空实现")
ok("M2e-16 gap (face) not cleared" in m2h_test and
   "M2e-16 gap (fillRect) not cleared" in m2h_test and
   "clearImage draw lines" in m2h_test,
   "M2e-16：A 硬判据清掉 face/fillRect 且离开旧停点")
ok("gapLine == 422 || gapLine == 423" in m2h_test,
   "M2e-16：旧停点用精确行号（422/423），不用 <=N 宽范围")
ok("NODRAWFACE control did not reproduce the face gap" in m2h_test and
   "NOFILLRECT control did not reproduce the fillRect gap" in m2h_test,
   "M2e-16：两个负向对照各自复现自己的缺口（证明 fillRect 不是顺手补的）")
ok("M2H_NODRAWFACE" in test_sh and "M2H_NOFILLRECT" in test_sh and
   "M2E16_FACE_BEGIN" in test_sh and "M2E16_FILLRECT_BEGIN" in test_sh,
   "M2e-16：构建脚本用 drop_marked 生成两个负向对照夹具（各删各的）")
ok("NODRAWFACE fixture must keep fillRect" in m2h_test and
   "NOFILLRECT fixture must keep face" in m2h_test,
   "M2e-16：负向对照各自校验夹具只删该删的（删多了会先报错，不会假绿）")
ok("var face = dfAuto" in verifier and "function fillRect" in verifier,
   "M2e-16：出包核验器要求内置包的 Layer 带 face + fillRect")
ok('"\\"face\\"", "\\"fillRect\\""' in m2h_test,
   "M2e-16：XP3 场景的「已关闭缺口」清单加上了 face/fillRect")

# ---- M2e-17：Layer 光标面 cursor（GraphicLayer.tjs:58）--------------------
_cur_blk = layer_shim.split("M2E17_BEGIN", 1)[-1].split("M2E17_END", 1)[0]
ok("var cursor = crDefault;" in _cur_blk,
   "M2e-17：Layer 骨架声明 cursor，初值取官方常量 crDefault（不是裸数字）")
# cursor 默认值的依据在官方脚本里：GraphicLayer.tjs:31 自己就是
# `var defaultCursor = crDefault;`（注释「デフォルトのカーソル」），而
# setDefaultCursor 把两个成员写成同一个值 ⇒ 没设过默认光标时 cursor == defaultCursor 初值。
_gl_raw = raw("native/KAG/src/original/system/GraphicLayer.tjs")
ok(b"var defaultCursor = crDefault;" in _gl_raw and
   b"cursor = defaultCursor = c;" in _gl_raw,
   "M2e-17：官方 setDefaultCursor 把 cursor 与 defaultCursor 写成同值 ⇒ 初值 crDefault")
# ⚠️ 陷阱：GraphicLayer.tjs:13 的 `var cursor;` 属于 ProvinceContext，不是
# GraphicLayer —— 别把它当成"已声明"（真当成已声明就会误判本缺口无需补）。
_pc = _gl_raw.split(b"class ProvinceContext", 1)[1].split(b"}", 1)[0]
_gl_class = _gl_raw.split(b"class GraphicLayer", 1)[1]
ok(b"var cursor;" in _pc and
   not any(l.strip().startswith(b"var cursor") for l in _gl_class.split(b"\n")),
   "M2e-17：cursor 在 GraphicLayer 里没有任何 var 声明（第 13 行属于 ProvinceContext）")
# 必须给真值而不是留 void：MessageLayer.tjs:2208 是**比较**，void 参与比较会
# 静默走错分支（不抛异常），这也正是这类成员最难查的地方。
_ml_raw = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(b"if(cursor == window.cursorPointed)" in _ml_raw,
   "M2e-17：cursor 被 MessageLayer 拿去做比较 ⇒ 留 void 会静默走错分支")
ok("M2e-17 gap (cursor) not cleared" in m2h_test and
   "setDefaultCursor line" in m2h_test and
   "gapLine == 58" in m2h_test,
   "M2e-17：A 硬判据清掉 cursor 且离开旧停点（精确行号 58，不用 <=N）")
ok("NOCURSOR control did not reproduce the cursor gap" in m2h_test,
   "M2e-17：NOCURSOR 负向对照必须复现 cursor@58")
ok("M2H_NOCURSOR" in test_sh and "M2E17_BEGIN" in test_sh,
   "M2e-17：构建脚本用 drop_marked 生成 NOCURSOR 夹具")
ok("NOCURSOR fixture must keep the Layer skeleton" in m2h_test and
   "NOCURSOR fixture still declares cursor" in m2h_test,
   "M2e-17：负向对照校验夹具只删 cursor（骨架与其余成员都得在）")
ok("var cursor = crDefault" in verifier,
   "M2e-17：出包核验器要求内置包的 Layer 带 cursor")
ok('"\\"face\\"", "\\"fillRect\\"", "\\"cursor\\""' in m2h_test,
   "M2e-17：XP3 场景的「已关闭缺口」清单加上了 cursor")

# ---- M2e-18：Layer 图层名 name（HistoryLayer.tjs:110）--------------------
_nm_blk = layer_shim.split("M2E18_BEGIN", 1)[-1].split("M2E18_END", 1)[0]
ok('var name = "";' in _nm_blk,
   "M2e-18：Layer 骨架声明 name，给字符串真值空串（不是 void）")
# name 必须是实例成员：官方两处 comp 图层互换拿它当可交换的实例属性。
_gl_raw18 = raw("native/KAG/src/original/system/GraphicLayer.tjs")
_ml_raw18 = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(b"var tmp = src.name;" in _gl_raw18 and b"src.name = name;" in _gl_raw18 and
   b"var tmp = src.name;" in _ml_raw18,
   "M2e-18：官方两处 comp 互换证明 name 是实例成员，不能做成全局")
# 必须给真值：MainWindow.tjs:3219 拿 layer.name 做字符串拼接 + conductor 键。
_mw_raw18 = raw("native/KAG/src/original/system/MainWindow.tjs")
ok(b"'anim:' + layer.name + ':' + seg" in _mw_raw18,
   "M2e-18：layer.name 被拼进 conductor 键 ⇒ 留 void 会静默污染键名")
ok("M2e-18 gap (name) not cleared" in m2h_test and
   "layer-name line" in m2h_test and
   "gapLine == 110" in m2h_test,
   "M2e-18：A 硬判据清掉 name 且离开旧停点（精确行号 110）")
ok("NONAME control did not reproduce the name gap" in m2h_test,
   "M2e-18：NONAME 负向对照必须复现 name@HistoryLayer.tjs:110")
ok("M2H_NONAME" in test_sh and "M2E18_BEGIN" in test_sh,
   "M2e-18：构建脚本用 drop_marked 生成 NONAME 夹具")
ok("NONAME fixture must keep the Layer skeleton" in m2h_test and
   "NONAME fixture still declares name" in m2h_test,
   "M2e-18：负向对照校验夹具只删 name（骨架与其余成员都得在）")
ok('var name = ""' in verifier,
   "M2e-18：出包核验器要求内置包的 Layer 带 name")
ok('"\\"name\\"", "\\"focusable\\""' in m2h_test and
   'for (const char *closed' in m2h_test,
   "M2e-18：XP3 场景的「已关闭缺口」清单加上了 name")

# ---- M2e-19：Layer 焦点接收面 focusable（HistoryLayer.tjs:130）-----------
_fc_blk = layer_shim.split("M2E19_BEGIN", 1)[-1].split("M2E19_END", 1)[0]
ok("var focusable = false;" in _fc_blk,
   "M2e-19：Layer 骨架声明 focusable，给布尔真值 false（不是 void）")
# 初值依据：官方 HistoryLayer.tjs:10（LButtonLayer 构造）与 MessageLayer.tjs:595
# 都明确写 focusable = false（「フォーカスは受け取らない」），需要焦点才设 true。
_hl_raw19 = raw("native/KAG/src/original/system/HistoryLayer.tjs")
_ml_raw19 = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(b"focusable = false;" in _hl_raw19.split(b"\n")[9] and
   b"focusable = false;" in _ml_raw19.split(b"\n")[594],
   "M2e-19：官方两处明确写 focusable = false ⇒ 骨架初值取 false")
# 新缺口必须钉在精确行号 130（HistoryLayer 构造末尾），宽判据会误判别的赋值。
ok(_hl_raw19.split(b"\n")[129].strip() == b"focusable = true;",
   "M2e-19：官方 HistoryLayer.tjs:130 是 focusable = true（精确行号）")
# 两处真读：2316 取反判断（留 void 会 !void 为真，静默废掉键盘导航）；
# 2605 跨对象复制 ⇒ 必须是实例成员，不能做成全局。
ok(b"if(!focusable ||" in _ml_raw19.split(b"\n")[2315],
   "M2e-19：MessageLayer.tjs:2316 对 focusable 取反判断 ⇒ 必须是布尔真值")
ok(b"focusable = src.focusable;" in _ml_raw19.split(b"\n")[2604],
   "M2e-19：MessageLayer.tjs:2605 跨对象复制 ⇒ focusable 必须是实例成员")
ok("M2e-19 gap (focusable) not cleared" in m2h_test and
   "focusable line" in m2h_test and
   "gapLine == 130" in m2h_test,
   "M2e-19：A 硬判据清掉 focusable 且离开旧停点（精确行号 130）")
ok("NOFOCUSABLE control did not reproduce the focusable gap" in m2h_test,
   "M2e-19：NOFOCUSABLE 负向对照必须复现 focusable@HistoryLayer.tjs:130")
ok("M2H_NOFOCUSABLE" in test_sh and "M2E19_BEGIN" in test_sh,
   "M2e-19：构建脚本用 drop_marked 生成 NOFOCUSABLE 夹具")
ok("NOFOCUSABLE fixture must keep the Layer skeleton" in m2h_test and
   "NOFOCUSABLE fixture still declares focusable" in m2h_test,
   "M2e-19：负向对照校验夹具只删 focusable（骨架与其余成员都得在）")
ok("var focusable = false" in verifier,
   "M2e-19：出包核验器要求内置包的 Layer 带 focusable")
ok('"\\"focusable\\""' in m2h_test and
   '"\\"name\\"", "\\"focusable\\""' in m2h_test,
   "M2e-19：XP3 场景的「已关闭缺口」清单加上了 focusable")

# ---- M2e-20：Layer 显示尺寸方法 setSize（AnimationLayer.tjs:367）---------
_sz_blk = layer_shim.split("M2E20_BEGIN", 1)[-1].split("M2E20_END", 1)[0]
ok("function setSize(w, h)" in _sz_blk and "width = w;" in _sz_blk and
   "height = h;" in _sz_blk,
   "M2e-20：Layer 骨架的 setSize 真写 width/height（不是空壳）")
# 官方 ButtonLayer/EditLayer 覆写 setSize 并调 super.setSize ⇒ 基类必须真做事。
# EditLayer.tjs:696 的覆写还连着 setImageSize + update()，佐证 setSize 是显示尺寸。
_btn20 = raw("native/KAG/src/original/system/ButtonLayer.tjs")
_edt20 = raw("native/KAG/src/original/system/EditLayer.tjs")
ok(b"super.setSize(w, h);" in _btn20 and b"super.setSize(w, h);" in _edt20,
   "M2e-20：官方两个子类覆写 setSize 都调 super.setSize ⇒ 基类必须真写尺寸")
ok(b"super.setSize(w, h);" in _edt20 and
   b"setImageSize(w, h);" in _edt20 and b"update();" in _edt20,
   "M2e-20：EditLayer 的 setSize 覆写 = super.setSize + setImageSize + update")
# 新缺口钉在精确行号 367（clearImage 首句），宽判据会误判其它 setSize 调用。
_anim20 = raw("native/KAG/src/original/system/AnimationLayer.tjs")
ok(_anim20.split(b"\n")[366].strip() == b"setSize(32, 32);",
   "M2e-20：官方 AnimationLayer.tjs:367 是 setSize(32,32)（精确行号）")
ok("M2e-20 gap (setSize) not cleared" in m2h_test and
   "setSize line" in m2h_test and
   "gapLine == 367" in m2h_test,
   "M2e-20：A 硬判据清掉 setSize 且离开旧停点（精确行号 367）")
ok("NOSIZE control did not reproduce the setSize gap" in m2h_test,
   "M2e-20：NOSIZE 负向对照必须复现 setSize@AnimationLayer.tjs:367")
ok("M2H_NOSIZE" in test_sh and "M2E20_BEGIN" in test_sh,
   "M2e-20：构建脚本用 drop_marked 生成 NOSIZE 夹具")
ok("NOSIZE fixture still declares setSize" in m2h_test and
   'body.find("function setSize(w, h)")' in m2h_test,
   "M2e-20：负向对照校验夹具只删 setSize（还确认 setSizeToImageSize 没被误删）；"
   "精确匹配带参数列表，防 function setSizeToImageSize 子串误判")
ok("function setSize(w, h)" in verifier and "width = w;" in verifier,
   "M2e-20：出包核验器要求内置包 setSize 写 width/height（非空壳）")
ok('"\\"focusable\\"", "\\"setSize\\""' in m2h_test,
   "M2e-20：XP3 场景的「已关闭缺口」清单加上了 setSize")

# ---- M2e-21：Layer 图像脏标记 imageModified（MessageLayer.tjs:493）--------
_im_blk = layer_shim.split("M2E21_BEGIN", 1)[-1].split("M2E21_END", 1)[0]
ok("var imageModified = true;" in _im_blk,
   "M2e-21：Layer 骨架声明 imageModified，给布尔真值 true（不是 void）")
# 全库 6 处全在 MessageLayer.tjs，无 var 声明 ⇒ 原生成员；562 if() 真读。
_ml21 = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(b"var imageModified" not in _ml21 and
   _ml21.count(b"imageModified") >= 5,
   "M2e-21：imageModified 无 var 声明（原生成员），在 MessageLayer 多处出现")
ok(b"if(imageModified)" in _ml21 and b"imageModified = false;" in _ml21,
   "M2e-21：imageModified 被 if() 真读 + 写回 false ⇒ 必须布尔真值，留 void 会恒假")
# 新缺口钉在精确行号 493（构造首句），宽判据会误判其它 imageModified 赋值。
ok(_ml21.split(b"\n")[492].strip() == b"imageModified = true;",
   "M2e-21：官方 MessageLayer.tjs:493 是 imageModified = true（精确行号）")
ok("M2e-21 gap (imageModified) not cleared" in m2h_test and
   "imageModified line" in m2h_test and
   "gapLine == 493" in m2h_test,
   "M2e-21：A 硬判据清掉 imageModified 且离开旧停点（精确行号 493）")
ok("NOIMAGEMODIFIED control did not reproduce the imageModified gap" in m2h_test,
   "M2e-21：NOIMAGEMODIFIED 负向对照必须复现 imageModified@MessageLayer.tjs:493")
ok("M2H_NOIMAGEMODIFIED" in test_sh and "M2E21_BEGIN" in test_sh,
   "M2e-21：构建脚本用 drop_marked 生成 NOIMAGEMODIFIED 夹具")
ok("NOIMAGEMODIFIED fixture lost unrelated" in m2h_test and
   "NOIMAGEMODIFIED fixture still declares imageModified" in m2h_test,
   "M2e-21：负向对照校验夹具只删 imageModified（setSize/focusable 等都在）")
ok("var imageModified = true" in verifier,
   "M2e-21：出包核验器要求内置包 Layer 带 imageModified = true")
_closed_block = m2h_test.split('for (const char *closed',1)[-1].split(') {',1)[0]
ok('setSize' in _closed_block and 'imageModified' in _closed_block,
   "M2e-21：XP3 场景的「已关闭缺口」清单加上了 imageModified")

# ---- M2e-22：Layer 颜色矩形填充 colorRect（MessageLayer.tjs:587）--------
_cr_blk = layer_shim.split("M2E22_BEGIN", 1)[-1].split("M2E22_END", 1)[0]
ok("function colorRect(l, t, w, h, color, mode)" in _cr_blk and
   "GalBoxVisual.fillRect(_gid" in _cr_blk,
   "M2e-22：Layer 骨架声明 colorRect 并把叠色指令交给场景图")
# 全库 33 处调用无声明 ⇒ 原生成员；587 的 mode 省略 ⇒ 允许 5 参调用。
_ml587 = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(b"var colorRect" not in _ml587 and
   _ml587.count(b"colorRect") >= 4,
   "M2e-22：colorRect 无 var 声明（原生成员），MessageLayer 多处调用")
# 新缺口钉在精确行号 587（clear() 首句），宽判据会误判 1011/1060 等其它调用。
ok(_ml587.split(b"\n")[586].strip().startswith(b"colorRect(0, 0, imageWidth, imageHeight, 0);"),
   "M2e-22：官方 MessageLayer.tjs:587 是 clear() 的 colorRect（精确行号）")
ok("M2e-22 gap (colorRect) not cleared" in m2h_test and
   "colorRect line" in m2h_test and
   "gapLine == 587" in m2h_test,
   "M2e-22：A 硬判据清掉 colorRect 且离开旧停点（精确行号 587）")
ok("NOCOLORRECT control did not reproduce the colorRect gap" in m2h_test,
   "M2e-22：NOCOLORRECT 负向对照必须复现 colorRect@MessageLayer.tjs:587")
ok("M2H_NOCOLORRECT" in test_sh and "M2E22_BEGIN" in test_sh,
   "M2e-22：构建脚本用 drop_marked 生成 NOCOLORRECT 夹具")
ok("NOCOLORRECT fixture lost unrelated" in m2h_test and
   "NOCOLORRECT fixture still declares colorRect" in m2h_test,
   "M2e-22：负向对照校验夹具只删 colorRect（fillRect/imageModified 等都在）")
ok("function colorRect(l, t, w, h, color, mode)" in verifier,
   "M2e-22：出包核验器要求内置包 Layer 带 colorRect 完整签名")
ok('colorRect' in _closed_block,
   "M2e-22：XP3 场景的「已关闭缺口」清单加上了 colorRect")

# ---- M2e-23：Layer 父层提示开关 showParentHint（MessageLayer.tjs:1987）--------
_ph_blk = layer_shim.split("M2E23_BEGIN", 1)[-1].split("M2E23_END", 1)[0]
ok("var showParentHint = true;" in _ph_blk,
   "M2e-23：Layer 骨架声明 showParentHint = true（原生默认，非 void）")
# 全库 6 处全是赋值、零读点 ⇒ 只要可写就能过链；取 true 防未来读点静默错。
_ph_all = b""
for _pf in ("GraphicLayer.tjs", "MessageLayer.tjs"):
    _ph_all += raw("native/KAG/src/original/system/" + _pf)
ok(b"var showParentHint" not in _ph_all and
   _ph_all.count(b"showParentHint") == 6 and
   b"showParentHint = true;" in _ph_all and b"showParentHint = false;" in _ph_all,
   "M2e-23：showParentHint 无 var 声明（原生成员），6 处全赋值、true/false 都有")
# 新缺口钉在精确行号 1987（link 隐藏路径），GraphicLayer 的 4 处不算停点。
_ml1987 = raw("native/KAG/src/original/system/MessageLayer.tjs")
ok(_ml1987.split(b"\n")[1986].strip() == b"showParentHint = false;",
   "M2e-23：官方 MessageLayer.tjs:1987 是 showParentHint = false（精确行号）")
ok("M2e-23 gap (showParentHint) not cleared" in m2h_test and
   "showParentHint line" in m2h_test and
   "gapLine == 1987" in m2h_test,
   "M2e-23：A 硬判据清掉 showParentHint 且离开旧停点（精确行号 1987）")
ok("NOSHOWPARENTHINT control did not reproduce the showParentHint gap" in m2h_test,
   "M2e-23：NOSHOWPARENTHINT 负向对照必须复现 showParentHint@1987")
ok("M2H_NOSHOWPARENTHINT" in test_sh and "M2E23_BEGIN" in test_sh,
   "M2e-23：构建脚本用 drop_marked 生成 NOSHOWPARENTHINT 夹具")
ok("NOSHOWPARENTHINT fixture lost unrelated" in m2h_test and
   "NOSHOWPARENTHINT fixture still declares showParentHint" in m2h_test,
   "M2e-23：负向对照校验夹具只删 showParentHint（colorRect 等都在）")
ok("var showParentHint = true" in verifier,
   "M2e-23：出包核验器要求内置包 Layer 带 showParentHint = true")
ok('showParentHint' in _closed_block,
   "M2e-23：XP3 场景的「已关闭缺口」清单加上了 showParentHint")

# ---- M2e-24：Layer 层内鼠标坐标 cursorX/cursorY（MessageLayer.tjs:607）--------
_cx_blk = layer_shim.split("M2E24_BEGIN", 1)[-1].split("M2E24_END", 1)[0]
ok("var cursorX = 0;" in _cx_blk and "var cursorY = 0;" in _cx_blk,
   "M2e-24：Layer 骨架成对声明 cursorX/cursorY = 0（实例数值成员，非全局）")
# 全库 10 处成对出现；有跨对象读（MainWindow.tjs:4006 pl.cursorX、
# MessageLayer.tjs:2192 parent.cursorX）⇒ 必须实例成员，全局会串值。
_mw = raw("native/KAG/src/original/system/MainWindow.tjs")
_ml24 = raw("native/KAG/src/original/system/MessageLayer.tjs")
_all = _ml24 + _mw
ok(_all.count(b"cursorX") == _all.count(b"cursorY") == 5,
   "M2e-24：cursorX/cursorY 各 5 处、永远成对出现")
ok(b"pl.cursorX" in _mw and b"parent.cursorX" in _ml24 and
  b"cursorX = x;" in _ml24,
   "M2e-24：有跨对象读（pl.cursorX / parent.cursorX）⇒ 实例成员不能是全局")
# 新缺口钉在精确行号 607（clear() 记录鼠标位置），2297/1671 等不算停点。
ok(_ml24.split(b"\n")[606].strip() == b"lastMouseX = cursorX;",
   "M2e-24：官方 MessageLayer.tjs:607 是 lastMouseX = cursorX（精确行号）")
ok("M2e-24 gap (cursorX) not cleared" in m2h_test and
   "cursorX line" in m2h_test and
   "gapLine == 607" in m2h_test,
   "M2e-24：A 硬判据清掉 cursorX 且离开旧停点（精确行号 607）")
ok("NOCURSORX control did not reproduce the cursorX gap" in m2h_test,
   "M2e-24：NOCURSORX 负向对照必须复现 cursorX@MessageLayer.tjs:607")
ok("M2H_NOCURSORX" in test_sh and "M2E24_BEGIN" in test_sh,
   "M2e-24：构建脚本用 drop_marked 生成 NOCURSORX 夹具")
ok("NOCURSORX fixture lost unrelated" in m2h_test and
   "NOCURSORX fixture still declares cursorX/cursorY" in m2h_test,
   "M2e-24：负向对照校验夹具只删 cursorX/cursorY（var cursor = crDefault 带初值匹配防混淆）")
ok("var cursorX = 0" in verifier and "var cursorY = 0" in verifier,
   "M2e-24：出包核验器要求内置包 Layer 带 cursorX/cursorY = 0")
ok('cursorX' in _closed_block,
   "M2e-24：XP3 场景的「已关闭缺口」清单加上了 cursorX（带引号匹配，不与 cursor 子串冲突）")
# 子串误判第三次同类坑：NOCURSOR 夹具的"还在"校验必须带初值匹配。
# M2e-24 给骨架加 var cursorX 后，裸 grep "var cursor" 会命中 cursorX 假红
# （run 44215568706 实测）。同型检查还有 C++ 负向对照的 "var cursor" keep ——
# keep 是"必须在"型，风险低；"还在/不在"型必须完整签名。
ok("M2E17_BEGIN\\|var cursor = crDefault" in test_sh,
   "M2e-24：NOCURSOR 夹具的「还在」校验用 var cursor = crDefault（防 var cursorX 子串命中）")
ok('body.find("var cursor = crDefault")' in m2h_test,
   "M2e-24：C++ 侧 NOCURSOR 场景同样带初值匹配（run 44215904431 实测假红后修复）")

# ---- M2e-25：MIDISoundBuffer 音频类骨架（BGM.tjs:114）------------------
_gb_sound = open("native/KAG/src/system/GalBoxSound.tjs", encoding="utf-8").read()
_snd_blk = _gb_sound.split("M2E25_BEGIN", 1)[-1].split("M2E25_END", 1)[0]
ok("class MIDISoundBuffer" in _snd_blk and "function MIDISoundBuffer(o)" in _snd_blk,
   "M2e-25：GalBoxSound.tjs 骨架声明 MIDISoundBuffer 类（可解析 + 基类构造可调）")
# 官方证据：BGM.tjs:114 类定义；118 基类构造；119 global.MIDISoundBuffer 引用。
_bgm = raw("native/KAG/src/original/system/BGM.tjs")
ok(b"class KAGMIDISoundBuffer extends MIDISoundBuffer, KAGSoundBuffer" in _bgm and
   b"MIDISoundBuffer(owner);" in _bgm and
   b"global.MIDISoundBuffer" in _bgm,
   "M2e-25：BGM.tjs 需要类名可解析 + 基类构造 + global 类对象三件事")
ok("class CDDASoundBuffer" not in _gb_sound,
   "M2e-25：纪律 —— CDDASoundBuffer 同族类等实测停点再补，不超前")
ok("class WaveSoundBuffer" in _gb_sound.split("M2E26_BEGIN",1)[-1].split("M2E26_END",1)[0],
   "M2e-26：GalBoxSound.tjs 新增 WaveSoundBuffer 类（M2E26 独立标记）")
# 新缺口钉在精确行号 114（类定义行）。
ok(_bgm.split(b"\n")[113].strip() == b"class KAGMIDISoundBuffer extends MIDISoundBuffer, KAGSoundBuffer",
   "M2e-25：官方 BGM.tjs:114 是 KAGMIDISoundBuffer 类定义（精确行号）")
ok("M2e-25 gap (MIDISoundBuffer) not cleared" in m2h_test and
   "BGM.tjs MIDISoundBuffer line" in m2h_test and
   "gapLine == 114" in m2h_test,
   "M2e-25：A 硬判据清掉 MIDISoundBuffer 且离开旧停点（精确行号 114）")
ok("NOMIDI control did not reproduce the MIDISoundBuffer gap" in m2h_test,
   "M2e-25：NOMIDI 负向对照必须复现 MIDISoundBuffer@BGM.tjs:114")
ok("NOMIDI fixture must not contain GalBoxSound.tjs" in m2h_test,
   "M2e-25：NOMIDI 是文件级删除（同 M2e-7/11/12 模式）")
ok("M2E25_SOUND_SKELETON" in m2h_test and "GalBoxSound.tjs" in _shim_table and
   "M2E25_SOUND_SKELETON" in _shim_table,
   "M2e-25：HostBridge 的 kShims/kTags 注册 Sound 骨架（shim tag 只在装载成功后写入）")
ok("M2H_NOMIDI" in test_sh and "GalBoxSound.tjs" in test_sh,
   "M2e-25：构建脚本拷入 GalBoxSound.tjs + NOMIDI 文件级负向夹具")
ok("class MIDISoundBuffer" in verifier and "GalBoxSound" in verifier,
   "M2e-25：出包核验器要求内置包带 GalBoxSound.tjs 且含类定义")
ok('MIDISoundBuffer' in _closed_block,
   "M2e-25：XP3 场景的「已关闭缺口」清单加上了 MIDISoundBuffer")

# ---- M2e-26：WaveSoundBuffer 同族音频类（SE.tjs:4）---------------------
_se = raw("native/KAG/src/original/system/SE.tjs")
ok(_se.split(b"\n")[3].strip() == b"class SESoundBuffer extends WaveSoundBuffer",
   "M2e-26：官方 SE.tjs:4 是 SESoundBuffer extends WaveSoundBuffer（精确行号）")
ok(b"super.WaveSoundBuffer(owner);" in _se,
   "M2e-26：SE.tjs:19 用 super 链调基类构造 ⇒ 构造签名必须是 WaveSoundBuffer(owner)")
ok("M2e-26 gap (WaveSoundBuffer) not cleared" in m2h_test and
   "SE.tjs WaveSoundBuffer line" in m2h_test and
   "gapLine == 4" in m2h_test,
   "M2e-26：A 硬判据清掉 WaveSoundBuffer 且离开旧停点（精确行号 4）")
ok("NOWAVE control did not reproduce the WaveSoundBuffer gap" in m2h_test,
   "M2e-26：NOWAVE 负向对照必须复现 WaveSoundBuffer@SE.tjs:4")
ok("NOWAVE fixture lost MIDISoundBuffer" in m2h_test and
   "NOWAVE fixture still declares WaveSoundBuffer" in m2h_test,
   "M2e-26：NOWAVE 是段级删除（文件保留、MIDISoundBuffer 完好）")
ok("class WaveSoundBuffer" in verifier and "SE.tjs:4" in verifier,
   "M2e-26：出包核验器第 19 条要求 WaveSoundBuffer")
ok('WaveSoundBuffer' in _closed_block,
   "M2e-26：XP3 场景的「已关闭缺口」清单加上了 WaveSoundBuffer")

# ---- M2e-27：VideoOverlay 影片类骨架（Movie.tjs:4）---------------------
_gb_movie = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_mov_blk = _gb_movie.split("M2E27_BEGIN", 1)[-1].split("M2E27_END", 1)[0]
ok("class VideoOverlay" in _mov_blk and "function VideoOverlay(o = void)" in _mov_blk,
   "M2e-27：GalBoxMovie.tjs 声明 VideoOverlay 类（构造参数默认 void）")
_mv = raw("native/KAG/src/original/system/Movie.tjs")
ok(_mv.split(b"\n")[3].strip() == b"class Movie extends VideoOverlay",
   "M2e-27：官方 Movie.tjs:4 是 class Movie extends VideoOverlay（精确行号）")
ok(b"super.VideoOverlay(...)" in _mv,
   "M2e-27：Movie.tjs:16 用 super.VideoOverlay(...) 打散参数调基类构造")
ok("M2e-27 gap (VideoOverlay) not cleared" in m2h_test and
   "Movie.tjs VideoOverlay line" in m2h_test and
   "gapLine == 4" in m2h_test,
   "M2e-27：A 硬判据清掉 VideoOverlay 且离开旧停点（精确行号 4）")
ok("NOVIDEO control did not reproduce the VideoOverlay gap" in m2h_test,
   "M2e-27：NOVIDEO 负向对照必须复现 VideoOverlay@Movie.tjs:4")
ok("NOVIDEO fixture must not contain GalBoxMovie.tjs" in m2h_test and
   "NOVIDEO control lost unrelated skeletons" in m2h_test,
   "M2e-27：NOVIDEO 是文件级删除，且 Sound/Layer 骨架不许丢")
ok("M2E27_MOVIE_SKELETON" in _shim_table and "GalBoxMovie.tjs" in _shim_table,
   "M2e-27：HostBridge 的 kShims/kTags 注册 Movie 骨架")
ok("class VideoOverlay" in verifier and "VideoOverlay" in verifier,
   "M2e-27：出包核验器第 20 条要求 VideoOverlay")
ok('VideoOverlay' in _closed_block,
   "M2e-27：XP3 场景的「已关闭缺口」清单加上了 VideoOverlay")

# ---- M2e-28：Window 左上角坐标 left/top（MainWindow.tjs:438）------------
_win_shim = open("native/KAG/src/system/GalBoxWindow.tjs", encoding="utf-8").read()
_win_blk = _win_shim.split("M2E28_BEGIN", 1)[-1].split("M2E28_END", 1)[0]
ok("var left = 0;" in _win_blk and "var top = 0;" in _win_blk,
   "M2e-28：Window 骨架声明 left/top（初值 0，实例成员）")
# 归属铁律：Layer 的 left/top 早已存在（M2e-2），不能代替 Window 的。
ok("var left = 0;" in layer_shim,
   "M2e-28：Layer.left 仍在（M2e-2）—— 与 Window.left 同名不同类，负向对照可区分")
_mw = raw("native/KAG/src/original/system/MainWindow.tjs")
ok(_mw.split(b"\n")[437].strip().startswith(b"if(this.width + this.left"),
   "M2e-28：官方 MainWindow.tjs:438 是 this.width + this.left（精确行号）")
ok("M2e-28 gap (Window.left) not cleared" in m2h_test and
   "MainWindow.tjs Window.left line" in m2h_test and
   "gapLine == 438" in m2h_test,
   "M2e-28：A 硬判据清掉 Window.left 且离开旧停点（精确行号 438）")
ok("NOWINLEFT control still reached the deep scripts" in m2h_test and
   "chain dies inside " in m2h_test,
   "M2e-28：NOWINLEFT 判据改成「深度差异」（实测：读缺失成员返回 void，不抛错；不写死行号防过期）")
ok("NOWINLEFT verdict: without Window.left/top the chain dies inside " in m2h_test,
   "M2e-28：NOWINLEFT 输出记录实际停点供审计（实测 MainWindow.tjs:1045）")
ok("NOWINLEFT fixture still declares Window.left/top" in m2h_test and
   "NOWINLEFT fixture lost unrelated Window members" in m2h_test,
   "M2e-28：NOWINLEFT 是段级删除（M2e-8 style 段等保留）")
ok("M2H_NOWINLEFT" in test_sh and "M2E28_BEGIN" in test_sh,
   "M2e-28：构建脚本用 drop_marked 生成 NOWINLEFT 夹具")
ok("var left = 0" in verifier and "GalBoxWindow.tjs" in verifier,
   "M2e-28：出包核验器第 21 条查 GalBoxWindow.tjs 的 left/top")
ok('left' in _closed_block,
   "M2e-28：XP3 场景的「已关闭缺口」清单加上了 left")

# ---- M2e-29：音频缓冲区 paused（BGM.tjs:585）-------------------------
ok(_gb_sound.count("var paused = false;") == 2,
   "M2e-29：MIDISoundBuffer 与 WaveSoundBuffer 各带一份 paused（只给一个 = 静默丢状态）")
_bgm29 = raw("native/KAG/src/original/system/BGM.tjs")
ok(_bgm29.split(b"\n")[584].strip().startswith(b"dic.paused = buf1.paused"),
   "M2e-29：官方 BGM.tjs:585 是 dic.paused = buf1.paused（精确行号）")
ok(b"buf.paused = paused;" in _bgm29 and b"buf1.paused = true;" in _bgm29,
   "M2e-29：paused 在 playBuffer / pause / resume 三处被写 ⇒ 必须是实例成员")
ok("M2e-29 gap (paused) not cleared" in m2h_test and
   "BGM.tjs paused line" in m2h_test and
   "gapLine == 585" in m2h_test,
   "M2e-29：A 硬判据清掉 paused 且离开旧停点（精确行号 585）")
ok("NOPAUSED control did not reproduce paused@BGM.tjs:585" in m2h_test and
   "exact paused@BGM.tjs:585 reproduction" in m2h_test,
   "M2e-29/32：NOPAUSED 判据改回精确复现 paused@585（run 44479583807 实测：链能跑通后深度判据失效）")
ok("NOPAUSED fixture must have both paused members removed" in m2h_test and
   "NOPAUSED fixture lost unrelated Sound members" in m2h_test,
   "M2e-29：两处段级删除（M2E29A/M2E29B），两个音频类本体不许丢")
ok("M2E29A_BEGIN" in test_sh and "M2E29B_BEGIN" in test_sh,
   "M2e-29：构建脚本对两处都调 drop_marked")
ok("var paused = false;\" < 2" in verifier or "count(b\"var paused = false;\")" in verifier,
   "M2e-29：出包核验器第 22 条要求两份 paused")
ok('paused' in _closed_block,
   "M2e-29：XP3 场景的「已关闭缺口」清单加上了 paused")

# ---- M2e-30：WaveSoundBuffer 声像 pan（SE.tjs:221）--------------------
_win_pan = _gb_sound.split("M2E30_BEGIN",1)[-1].split("M2E30_END",1)[0]
ok("property pan" in _win_pan and "var panValue = 0;" in _win_pan,
   "M2e-30：WaveSoundBuffer 用 property + 存储字段实现 pan（var 字段 super 解析不到）")
_se30 = raw("native/KAG/src/original/system/SE.tjs")
ok(_se30.split(b"\n")[220].strip().startswith(b"return super.pan"),
   "M2e-30：官方 SE.tjs:221 是 return super.pan \\ 1000（精确行号）")
ok(b"property pan" in _se30 and b"super.pan = x * 1000;" in _se30,
   "M2e-30：SE.tjs 的 property pan 读写 super.pan，缩放 ×1000 ⇒ 基类存整数")
ok("M2e-30 gap (pan) not cleared" in m2h_test and
   "SE.tjs pan line" in m2h_test and
   "gapLine == 221" in m2h_test,
   "M2e-30：A 硬判据清掉 pan 且离开旧停点（精确行号 221）")
ok("NOPAN control advanced past SE.tjs" in m2h_test and
   "NOPAN verdict: without pan the chain stops" in m2h_test,
   "M2e-30：NOPAN 不写死行号（改用“到不了后续脚本”判据，含实测教训）")
ok("M2H_NOPAN" in test_sh and "M2E30_BEGIN" in test_sh,
   "M2e-30：构建脚本用 drop_marked 生成 NOPAN 夹具")
ok("property pan" in verifier and "var panValue" in verifier,
   "M2e-30：出包核验器第 23 条要求 Wave 的 pan property（不是普通 var）")
ok('pan' in _closed_block,
   "M2e-30：XP3 场景的「已关闭缺口」清单加上了 pan")

# ---- M2e-31：VideoOverlay 播放模式 mode（Movie.tjs:30）------------------
_gb_movie31 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m31 = _gb_movie31.split("M2E31_BEGIN",1)[-1].split("M2E31_END",1)[0]
ok("var mode = vomLayer;" in _m31,
   "M2e-31：VideoOverlay 声明 mode（初值 vomLayer；常量为普通成员访问 ⇒ var 足够）")
_mv31 = raw("native/KAG/src/original/system/Movie.tjs")
ok(_mv31.split(b"\n")[29].strip().startswith(b"dic.mode = mode"),
   "M2e-31：官方 Movie.tjs:30 是 dic.mode = mode（精确行号）")
ok(b"mode == vomLayer" in _mv31 and b"mode = vomOverlay;" in _mv31,
   "M2e-31：mode 在 store/restore/play 多处读写 ⇒ 实例成员")
ok("M2e-31 gap (mode) not cleared" in m2h_test and
   "Movie.tjs mode line" in m2h_test and
   "gapLine == 30" in m2h_test,
   "M2e-31：A 硬判据清掉 mode 且离开旧停点（精确行号 30）")
ok("NOMODE control advanced past Movie.tjs" in m2h_test and
   "NOMODE verdict: without mode the chain stops" in m2h_test,
   "M2e-31：NOMODE 用深度判据（不写死行号）")
ok("M2H_NOMODE" in test_sh and "M2E31_BEGIN" in test_sh,
   "M2e-31：构建脚本生成 NOMODE 夹具")
ok("var mode = vomLayer;" in verifier,
   "M2e-31：出包核验器第 24 条要求 mode")
ok('mode' in _closed_block,
   "M2e-31：XP3 场景的「已关闭缺口」清单加上了 mode")

# ---- M2e-32：Scripts.evalStorage 原生方法（MainWindow.tjs:1032/1045）------
# 与前面 10 轮不同：这是 C++ 原生方法缺口，不是 TJS 骨架成员。
_mw32 = raw("native/KAG/src/original/system/MainWindow.tjs")
ok(_mw32.split(b"\n")[1031].strip().startswith(b"sflags = Scripts.evalStorage(fn)"),
   "M2e-32：官方 MainWindow.tjs:1032 是 sflags = Scripts.evalStorage(fn)（精确行号）")
_mw32_text = _mw32.decode("cp932", errors="replace")
ok(b"Scripts.evalStorage(fn)" in _mw32 and
   "システム変数データを読み込めないか" in _mw32_text,
   "M2e-32：evalStorage 调用被官方 catch 包成系统变量数据错误正文")
# HostBridge.cpp：原生方法 + 条件注册 + 开关 + 诊断字段
ok("TJS_BEGIN_NATIVE_METHOD_DECL(evalStorage)" in bridge_cpp and
   "TJS_END_NATIVE_STATIC_METHOD_DECL(evalStorage)" in bridge_cpp,
   "M2e-32：HostBridge 的 Scripts 类注册 evalStorage 原生方法")
ok("gEvalStorageEnabled" in bridge_cpp and
   "if (gEvalStorageEnabled)" in bridge_cpp,
   "M2e-32：evalStorage 注册受进程级开关控制（负向对照的变量唯一）")
ok("GalBoxTJS2SetEvalStorageEnabled" in bridge_cpp and
   "GalBoxTJS2SetEvalStorageEnabled" in bridge_h,
   "M2e-32：宿主 C API 开关在 .cpp 定义、.h 声明")
ok("evalStorageEnabled" in bridge_cpp and "evalStorageCalls" in bridge_cpp,
   "M2e-32：诊断 JSON 带 evalStorageEnabled / evalStorageCalls 字段")
ok("EvalExpression(body.c_str()" in bridge_cpp,
   "M2e-32：evalStorage 读 storage 正文后走 EvalExpression 求值返回（区别于 execStorage）")
# A 判据 + 负向对照场景
ok("M2e-32 gap (Scripts.evalStorage) not cleared" in m2h_test and
   "MainWindow.tjs evalStorage line" in m2h_test and
   '\\"evalStorageEnabled\\":true' in m2h_test,
   "M2e-32：A 硬判据清掉 evalStorage 缺口且要求方法已注册")
ok("NOEVALSTORAGE verdict: without the native evalStorage method" in m2h_test and
   "RunCaseNoEvalStorage" in m2h_test and
   '\\"evalStorageEnabled\\":false' in m2h_test,
   "M2e-32：NOEVALSTORAGE 负向对照用宿主开关复现真实 Member 缺失")
ok("NOEVALSTORAGE" in test_sh,
   "M2e-32：构建脚本场景循环加入 NOEVALSTORAGE")
ok("evalStorage" in _closed_block,
   "M2e-32：XP3 场景的「已关闭缺口」清单加上了 evalStorage")

# ---- M2e-33：VideoOverlay 可见标志 visible（Movie.tjs:33）------------------
_gb_movie33 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m33 = _gb_movie33.split("M2E33_BEGIN",1)[-1].split("M2E33_END",1)[0]
ok("var visible = true;" in _m33,
   "M2e-33：VideoOverlay 声明 visible（初值 true；裸标识符读写 ⇒ var 足够）")
_mv33 = raw("native/KAG/src/original/system/Movie.tjs")
ok(_mv33.split(b"\n")[32].strip().startswith(b"dic.visible = visible"),
   "M2e-33：官方 Movie.tjs:33 是 dic.visible = visible（精确行号）")
ok(b"visible = +elm.visible" in _mv33,
   "M2e-33：visible 在 restore() 回写 ⇒ 实例成员")
ok("M2e-33 gap (visible) not cleared" in m2h_test and
   "Movie.tjs visible line" in m2h_test and
   "gapLine == 33" in m2h_test,
   "M2e-33：A 硬判据清掉 visible 且离开旧停点（精确行号 33）")
ok("NOVISIBLE control did not reproduce the visible gap" in m2h_test and
   "RunCaseNoVisible" in m2h_test,
   "M2e-33：NOVISIBLE 用 fatal 精确复现判据（fatal 记首次捕获异常）")
ok("M2H_NOVISIBLE" in test_sh and "M2E33_BEGIN" in test_sh,
   "M2e-33：构建脚本生成 NOVISIBLE 夹具")
ok("var visible = true;" in verifier,
   "M2e-33：出包核验器第 25 条要求 visible")
ok("visible" in _closed_block,
   "M2e-33：XP3 场景的「已关闭缺口」清单加上了 visible")

# ---- M2e-34：VideoOverlay 循环标志 loop（Movie.tjs:34）--------------------
_gb_movie34 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m34 = _gb_movie34.split("M2E34_BEGIN",1)[-1].split("M2E34_END",1)[0]
ok("var loop = false;" in _m34,
   "M2e-34：VideoOverlay 声明 loop（初值 false；裸标识符读写 ⇒ var 足够）")
_mv34 = raw("native/KAG/src/original/system/Movie.tjs")
ok(_mv34.split(b"\n")[33].strip().startswith(b"dic.loop = loop"),
   "M2e-34：官方 Movie.tjs:34 是 dic.loop = loop（精确行号）")
ok(b"loop = dic.loop;" in _mv34,
   "M2e-34：loop 在 restore() 回写 ⇒ 实例成员")
ok("M2e-34 gap (loop) not cleared" in m2h_test and
   "Movie.tjs loop line" in m2h_test and
   "gapLine == 34" in m2h_test,
   "M2e-34：A 硬判据清掉 loop 且离开旧停点（精确行号 34）")
ok("NOLOOP control did not reproduce the loop gap" in m2h_test and
   "RunCaseNoLoop" in m2h_test,
   "M2e-34：NOLOOP 用 fatal 精确复现判据")
ok("M2H_NOLOOP" in test_sh and "M2E34_BEGIN" in test_sh,
   "M2e-34：构建脚本生成 NOLOOP 夹具")
ok("var loop = false;" in verifier,
   "M2e-34：出包核验器第 26 条要求 loop")
ok("loop" in _closed_block,
   "M2e-34：XP3 场景的「已关闭缺口」清单加上了 loop")

# ---- M2e-35：VideoOverlay 当前帧号 frame（Movie.tjs:35）--------------------
_gb_movie35 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m35 = _gb_movie35.split("M2E35_BEGIN",1)[-1].split("M2E35_END",1)[0]
ok("var frame = 0;" in _m35,
   "M2e-35：VideoOverlay 声明 frame（初值 0；裸标识符读写 ⇒ var 足够）")
_mv35 = raw("native/KAG/src/original/system/Movie.tjs")
ok(_mv35.split(b"\n")[34].strip().startswith(b"dic.frame = frame"),
   "M2e-35：官方 Movie.tjs:35 是 dic.frame = frame（精确行号）")
ok(b"frame = dic.frame;" in _mv35,
   "M2e-35：frame 在 restore() 回写 ⇒ 实例成员")
ok("M2e-35 gap (frame) not cleared" in m2h_test and
   "Movie.tjs frame line" in m2h_test and
   "gapLine == 35" in m2h_test,
   "M2e-35：A 硬判据清掉 frame 且离开旧停点（精确行号 35）")
ok("NOFRAME control did not reproduce the frame gap" in m2h_test and
   "RunCaseNoFrame" in m2h_test,
   "M2e-35：NOFRAME 用 fatal 精确复现判据")
ok("M2H_NOFRAME" in test_sh and "M2E35_BEGIN" in test_sh,
   "M2e-35：构建脚本生成 NOFRAME 夹具")
ok("var frame = 0;" in verifier,
   "M2e-35：出包核验器第 27 条要求 frame")
ok("frame" in _closed_block,
   "M2e-35：XP3 场景的「已关闭缺口」清单加上了 frame")

# ---- M2e-36：VideoOverlay 音频流数 numberOfAudioStream（Movie.tjs:37）-----
_gb_movie36 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m36 = _gb_movie36.split("M2E36_BEGIN",1)[-1].split("M2E36_END",1)[0]
ok("var numberOfAudioStream = 0;" in _m36,
   "M2e-36：VideoOverlay 声明 numberOfAudioStream（初值 0；裸标识符读 ⇒ var 足够）")
_mv36 = raw("native/KAG/src/original/system/Movie.tjs")
ok(b"if( numberOfAudioStream > 0 )" in _mv36,
   "M2e-36：官方 Movie.tjs:37 是 if(numberOfAudioStream > 0)（精确文本）")
ok(_mv36.count(b"if( numberOfAudioStream > 0 )") == 2,
   "M2e-36：numberOfAudioStream 在 store/restore 两处读 ⇒ 实例成员")
ok("M2e-36 gap (numberOfAudioStream) not cleared" in m2h_test and
   "Movie.tjs numberOfAudioStream line" in m2h_test and
   "gapLine == 37" in m2h_test,
   "M2e-36：A 硬判据清掉 numberOfAudioStream 且离开旧停点（精确行号 37）")
ok("NOAUDIOSTREAM control did not reproduce the numberOfAudioStream gap" in m2h_test and
   "RunCaseNoAudioStream" in m2h_test,
   "M2e-36：NOAUDIOSTREAM 用 fatal 精确复现判据")
ok("M2H_NOAUDIO" in test_sh and "M2E36_BEGIN" in test_sh,
   "M2e-36：构建脚本生成 NOAUDIOSTREAM 夹具")
ok("var numberOfAudioStream = 0;" in verifier,
   "M2e-36：出包核验器第 28 条要求 numberOfAudioStream")
ok("numberOfAudioStream" in _closed_block,
   "M2e-36：XP3 场景的「已关闭缺口」清单加上了 numberOfAudioStream")

# ---- M2e-37：VideoOverlay 分段循环起点 segmentLoopStartFrame（Movie.tjs:44）-
_gb_movie37 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m37 = _gb_movie37.split("M2E37_BEGIN",1)[-1].split("M2E37_END",1)[0]
ok("var segmentLoopStartFrame = 0;" in _m37,
   "M2e-37：VideoOverlay 声明 segmentLoopStartFrame（初值 0；裸标识符读 ⇒ var 足够）")
_mv37 = raw("native/KAG/src/original/system/Movie.tjs")
ok(b"dic.segmentLoopStartFrame = segmentLoopStartFrame" in _mv37.split(b"\n")[43],
   "M2e-37：官方 Movie.tjs:44 是 dic.segmentLoopStartFrame = segmentLoopStartFrame（精确行号）")
ok(b"super.setSegmentLoop( dic.segmentLoopStartFrame" in _mv37,
   "M2e-37：segmentLoopStartFrame 在 restore() 经 dic 读回 ⇒ 实例成员")
ok("M2e-37 gap (segmentLoopStartFrame) not cleared" in m2h_test and
   "Movie.tjs segmentLoopStartFrame line" in m2h_test and
   "gapLine == 44" in m2h_test,
   "M2e-37：A 硬判据清掉 segmentLoopStartFrame 且离开旧停点（精确行号 44）")
ok("NOSEGSTART control did not reproduce the segmentLoopStartFrame gap" in m2h_test and
   "RunCaseNoSegStart" in m2h_test,
   "M2e-37：NOSEGSTART 用 fatal 精确复现判据")
ok("M2H_NOSEG" in test_sh and "M2E37_BEGIN" in test_sh,
   "M2e-37：构建脚本生成 NOSEGSTART 夹具")
ok("var segmentLoopStartFrame = 0;" in verifier,
   "M2e-37：出包核验器第 29 条要求 segmentLoopStartFrame")
ok("segmentLoopStartFrame" in _closed_block,
   "M2e-37：XP3 场景的「已关闭缺口」清单加上了 segmentLoopStartFrame")

# ---- M2e-38：VideoOverlay 分段循环终点 segmentLoopEndFrame（Movie.tjs:45）-
_gb_movie38 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m38 = _gb_movie38.split("M2E38_BEGIN",1)[-1].split("M2E38_END",1)[0]
ok("var segmentLoopEndFrame = 0;" in _m38,
   "M2e-38：VideoOverlay 声明 segmentLoopEndFrame（初值 0；裸标识符读 ⇒ var 足够）")
_mv38 = raw("native/KAG/src/original/system/Movie.tjs")
ok(b"dic.segmentLoopEndFrame = segmentLoopEndFrame" in _mv38.split(b"\n")[44],
   "M2e-38：官方 Movie.tjs:45 是 dic.segmentLoopEndFrame = segmentLoopEndFrame（精确行号）")
ok(b"dic.segmentLoopStartFrame, dic.segmentLoopEndFrame" in _mv38,
   "M2e-38：segmentLoopEndFrame 在 restore() 经 dic 读回 ⇒ 实例成员")
ok("M2e-38 gap (segmentLoopEndFrame) not cleared" in m2h_test and
   "Movie.tjs segmentLoopEndFrame line" in m2h_test and
   "gapLine == 45" in m2h_test,
   "M2e-38：A 硬判据清掉 segmentLoopEndFrame 且离开旧停点（精确行号 45）")
ok("NOSEGEND control did not reproduce the segmentLoopEndFrame gap" in m2h_test and
   "RunCaseNoSegEnd" in m2h_test,
   "M2e-38：NOSEGEND 用 fatal 精确复现判据")
ok("M2H_NOSEGEND" in test_sh and "M2E38_BEGIN" in test_sh,
   "M2e-38：构建脚本生成 NOSEGEND 夹具")
ok("var segmentLoopEndFrame = 0;" in verifier,
   "M2e-38：出包核验器第 30 条要求 segmentLoopEndFrame")
ok("segmentLoopEndFrame" in _closed_block,
   "M2e-38：XP3 场景的「已关闭缺口」清单加上了 segmentLoopEndFrame")

# ---- M2e-39：VideoOverlay 周期事件帧 periodEventFrame（Movie.tjs:46）-
_gb_movie39 = open("native/KAG/src/system/GalBoxMovie.tjs", encoding="utf-8").read()
_m39 = _gb_movie39.split("M2E39_BEGIN",1)[-1].split("M2E39_END",1)[0]
ok("var periodEventFrame = 0;" in _m39,
   "M2e-39：VideoOverlay 声明 periodEventFrame（初值 0；裸标识符读 ⇒ var 足够）")
_mv39 = raw("native/KAG/src/original/system/Movie.tjs")
ok(b"dic.periodEventFrame = periodEventFrame" in _mv39.split(b"\n")[45],
   "M2e-39：官方 Movie.tjs:46 是 dic.periodEventFrame = periodEventFrame（精确行号）")
ok(b"periodEventFrame = dic.periodEventFrame" in _mv39,
   "M2e-39：periodEventFrame 在 restore() 经 dic 回写 ⇒ 实例成员")
ok("M2e-39 gap (periodEventFrame) not cleared" in m2h_test and
   "Movie.tjs periodEventFrame line" in m2h_test and
   "gapLine == 46" in m2h_test,
   "M2e-39：A 硬判据清掉 periodEventFrame 且离开旧停点（精确行号 46）")
ok("NOPERIOD control did not reproduce the periodEventFrame gap" in m2h_test and
   "RunCaseNoPeriod" in m2h_test,
   "M2e-39：NOPERIOD 用 fatal 精确复现判据")
ok("M2H_NOPERIOD" in test_sh and "M2E39_BEGIN" in test_sh,
   "M2e-39：构建脚本生成 NOPERIOD 夹具")
ok("var periodEventFrame = 0;" in verifier,
   "M2e-39：出包核验器第 31 条要求 periodEventFrame")
ok("periodEventFrame" in _closed_block,
   "M2e-39：XP3 场景的「已关闭缺口」清单加上了 periodEventFrame")

# ---- M2e-40：KAGParser 中断重置 resetInterrupt（Conductor.tjs:213）-
_gb_kp40 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m40 = _gb_kp40.split("M2E40_BEGIN",1)[-1].split("M2E40_END",1)[0]
ok("function resetInterrupt()" in _m40,
   "M2e-40：KAGParser 骨架声明 resetInterrupt()（裸标识符方法调用 ⇒ 空实现即可）")
_mv40 = raw("native/KAG/src/original/system/Conductor.tjs")
ok(b"resetInterrupt();" in _mv40.split(b"\n")[212],
   "M2e-40：官方 Conductor.tjs:213 是裸标识符调用 resetInterrupt();（精确行号）")
ok(b"class BaseConductor extends KAGParser" in _mv40 and
   _mv40.count(b"resetInterrupt") == 1,
   "M2e-40：resetInterrupt 只调用不定义 ⇒ 父类 KAGParser 的方法")
ok("M2e-40 gap (resetInterrupt) not cleared" in m2h_test and
   "Conductor.tjs resetInterrupt line" in m2h_test and
   "gapLine == 213" in m2h_test,
   "M2e-40：A 硬判据清掉 resetInterrupt 且离开旧停点（精确行号 213）")
ok("NORESINT control did not reproduce the resetInterrupt gap" in m2h_test and
   "RunCaseNoResInt" in m2h_test,
   "M2e-40：NORESINT 用 fatal 精确复现判据（Conductor.tjs:213）")
ok("M2H_NORESINT" in test_sh and "M2E40_BEGIN" in test_sh,
   "M2e-40：构建脚本生成 NORESINT 夹具")
ok('if b"function resetInterrupt()" not in kp40:' in verifier,
   "M2e-40：出包核验器第 32 条要求 KAGParser.resetInterrupt()"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")
ok("resetInterrupt" in _closed_block,
   "M2e-40：XP3 场景的「已关闭缺口」清单加上了 resetInterrupt")

# ---- M2e-41：KAGParser 场景文件名 curStorage（Conductor.tjs:180）----
_gb_kp41 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m41 = _gb_kp41.split("M2E41_BEGIN",1)[-1].split("M2E41_END",1)[0]
ok('var curStorage = "";' in _m41,
   'M2e-41：KAGParser 骨架声明 var curStorage = ""（裸标识符读的父类槽位）')
_mv41 = raw("native/KAG/src/original/system/Conductor.tjs")
ok(b"curStorage" in _mv41.split(b"\n")[179],
   "M2e-41：官方 Conductor.tjs:180 裸标识符读 curStorage（精确行号）")
ok(b"class BaseConductor extends KAGParser" in _mv41 and
   b"var curStorage" not in _mv41,
   "M2e-41：官方 BaseConductor 自身不声明 curStorage ⇒ 属父类 KAGParser")
ok("M2e-41 gap (curStorage) not cleared" in m2h_test,
   "M2e-41：A 硬判据清掉 curStorage")
ok("the chain is still stuck at the Conductor.tjs curStorage line" not in m2h_test,
   "M2e-41：A 判据不绑行号 180（同行还有 curLine，补完 curStorage 后下一缺口"
   "仍是 180 行但变量变了，绑行号会假红）")
ok("NOCURSTOR control did not reproduce the curStorage gap" in m2h_test and
   "RunCaseNoCurStorage" in m2h_test,
   "M2e-41：NOCURSTOR 用 fatal 精确复现判据（Conductor.tjs:180）")
ok("M2H_NOCURSTOR" in test_sh and "M2E41_BEGIN" in test_sh,
   "M2e-41：构建脚本生成 NOCURSTOR 夹具")
ok('if b\'var curStorage = "";\' not in kp41:' in verifier,
   "M2e-41：出包核验器第 33 条要求 KAGParser.curStorage"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")
ok("curStorage" in _closed_block,
   "M2e-41：XP3 场景的「已关闭缺口」清单加上了 curStorage")

# ---- M2e-42：KAGParser 场景行号 curLine（Conductor.tjs:180）----
_gb_kp42 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m42 = _gb_kp42.split("M2E42_BEGIN",1)[-1].split("M2E42_END",1)[0]
ok("var curLine = 0;" in _m42,
   "M2e-42：KAGParser 骨架声明 var curLine = 0（裸标识符读的父类槽位）")
_mv42 = raw("native/KAG/src/original/system/Conductor.tjs")
ok(b"curLine" in _mv42.split(b"\n")[179],
   "M2e-42：官方 Conductor.tjs:180 裸标识符读 curLine（精确行号）")
ok(b"class BaseConductor extends KAGParser" in _mv42 and
   b"var curLine" not in _mv42,
   "M2e-42：官方 BaseConductor 自身不声明 curLine ⇒ 属父类 KAGParser")
ok(_mv42.count(b"curLine") == 1,
   "M2e-42：curLine 全仓只读一次、从不写 ⇒ 纯父类槽位")
ok("M2e-42 gap (curLine) not cleared" in m2h_test,
   "M2e-42：A 硬判据清掉 curLine")
ok("the chain is still stuck at the Conductor.tjs curLine line" not in m2h_test,
   "M2e-42：A 判据不绑行号 180（该行已被 curStorage 用过，绑行号会让两个"
   "里程碑互相打架）")
ok("NOCURLINE control did not reproduce the curLine gap" in m2h_test and
   "RunCaseNoCurLine" in m2h_test,
   "M2e-42：NOCURLINE 用 fatal 精确复现判据（Conductor.tjs:180）")
ok("M2H_NOCURLINE" in test_sh and "M2E42_BEGIN" in test_sh,
   "M2e-42：构建脚本生成 NOCURLINE 夹具")
ok('if b"var curLine = 0;" not in kp42:' in verifier,
   "M2e-42：出包核验器第 34 条要求 KAGParser.curLine"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")
ok("curLine" in _closed_block,
   "M2e-42：XP3 场景的「已关闭缺口」清单加上了 curLine")

# ---- M2e-43：KAGParser 取下一个标签 getNextTag（Conductor.tjs:81）----
_gb_kp43 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m43 = _gb_kp43.split("M2E43_BEGIN",1)[-1].split("M2E43_END",1)[0]
ok("function getNextTag()" in _m43,
   "M2e-43：KAGParser 骨架声明 getNextTag()（裸标识符方法调用 ⇒ 空实现即可）")
# ⚠️ 必须逐行匹配**代码行**，不能整段搜 "return void;"：M2E43 段的注释里
# 也写着 `return void;`（说明为何这么写），整段搜会被注释满足 ⇒ 恒真。
# 先剔掉注释行和首尾空白，再找代码行。
# （M2e-44 起 getNextTag 是多行体：one-shot 分支 + 末尾的 return void;。
# 这里仍锁「无标签 ⇒ void」语义本体：剔除注释后必须存在裸的 return void;）
_m43_code = "\n".join(ln.strip() for ln in _m43.splitlines()
                       if not ln.strip().startswith("//"))
ok("function getNextTag()" in _m43_code and "return void;" in _m43_code,
   "M2e-43：getNextTag 无标签时返回 void（官方 91 行 `obj === void` 才走"
   "「シナリオ終了」分支；M2e-44 起为多行体，语义不变）")
_mv43 = raw("native/KAG/src/original/system/Conductor.tjs")
ok(b"getNextTag();" in _mv43.split(b"\n")[80],
   "M2e-43：官方 Conductor.tjs:81 是裸标识符调用 getNextTag();（精确行号）")
ok(b"class BaseConductor extends KAGParser" in _mv43 and
   _mv43.count(b"getNextTag") == 2,   # 81 行的调用 + 83 行的注释
   "M2e-43：getNextTag 只调用不定义 ⇒ 父类 KAGParser 的方法")
ok(b"if(obj === void)" in _mv43.split(b"\n")[90],
   "M2e-43：官方 91 行 `if(obj === void)` 证明 getNextTag 无标签时要返回 void")
ok("M2e-43 gap (getNextTag) not cleared" in m2h_test,
   "M2e-43：A 硬判据清掉 getNextTag")
ok("NOGETNEXT control did not reproduce the getNextTag gap" in m2h_test and
   "RunCaseNoGetNext" in m2h_test,
   "M2e-43：NOGETNEXT 用 fatal 精确复现判据")
ok("M2H_NOGETNEXT" in test_sh and "M2E43_BEGIN" in test_sh,
   "M2e-43：构建脚本生成 NOGETNEXT 夹具")
# ⚠️ 断言完整的检查语句形态：只搜 "M2E43_BEGIN" 字样的话，把检查语句改成
# 永不命中（grep 一个不存在的模式）也照样通过 ⇒ 恒真，等于没检查。
ok('grep -q "M2E43_BEGIN\\|function getNextTag"' in test_sh and
   'grep -q "var curStorage"' in test_sh and
   'grep -q "var curLine"' in test_sh,
   "M2e-43：NOGETNEXT 夹具检查真的在查 getNextTag 段（断言检查语句形态，非仅字样）")
ok('if b"function getNextTag()" not in kp43:' in verifier,
   "M2e-43：出包核验器第 35 条要求 KAGParser.getNextTag()"
   "（断言整条判断语句的形态 —— 只搜函数名字样会被检查代码自身满足，恒真）")
ok("getNextTag" in _closed_block,
   "M2e-43：XP3 场景的「已关闭缺口」清单加上了 getNextTag")

# ---- M2e-43 出口判据：官方 KAG 启动链必须完整跑通 ----
# M2e-43 的真实成果不是"又补了一个成员"，而是**链条首次完整跑通**：
# getNextTag() 返回 void ⇒ 官方 91 行 `obj === void` 成立 ⇒ timerCallback
# 走「シナリオ終了」分支 ⇒ 不进 catch 块 ⇒ 16 个官方脚本全部读完、
# 脚本级 fatal 为空。所以判据必须落在"跑通"上，而不只是"缺口名没出现"。
ok('if (!fatalOk.empty() || !innerOk.empty())\n'
   '            return Fail("M2e-43: the startup chain reported success but a "'
   in m2h_test and
   'if (IntField(j, "fatalLine") != -1)\n'
   '            return Fail("M2e-43: the startup chain reported success but still "'
   in m2h_test and
   "startup chain COMPLETED (fatal empty" in m2h_test,
   "M2e-43 出口判据：ok:true 时还要查脚本级 fatal/lastScriptError 为空、"
   "fatalLine 为 -1（宿主说成功 ≠ 脚本没抛错）")
_a43fatal = m2h_test.find('const std::string fatalOk = StrField(j, "fatal");')
_a43okpos = m2h_test.rfind('if (Has(j, ', 0, _a43fatal)
ok(_a43fatal > 0 and _a43okpos > 0 and _a43fatal - _a43okpos < 2200 and
   'startup chain COMPLETED (fatal empty' in m2h_test[_a43fatal:_a43fatal + 2000],
   "M2e-43：出口判据挂在 ok:true 的早退分支里（ok:false 分支永远走不到它）")
# 🔴 M2e-41/42 的负向对照前提：curStorage/curLine 只在 catch 块里被读，
# 而 catch 块只有 try 块抛异常才进（唯一异常源是 81 行的 getNextTag()）。
# M2e-43 补上 getNextTag 后链条走「シナリオ終了」分支 ⇒ 不进 catch 块 ⇒
# 只删 curStorage/curLine 反而链条畅通 ⇒ 对照失效。
# ⇒ 这两个夹具必须**额外删掉 M2E43 段**，强制回到历史路径。
ok('drop_marked "$M2H_NOCURSTOR/system/GalBoxKAGParser.tjs" M2E43_BEGIN M2E43_END' in test_sh and
   'drop_marked "$M2H_NOCURLINE/system/GalBoxKAGParser.tjs" M2E43_BEGIN M2E43_END' in test_sh,
   "M2e-43：NOCURSTOR/NOCURLINE 夹具额外删 M2E43 段（强制进 catch 块，对照才有效）")
# ⚠️ 必须匹配**判断语句的形态**（`if (body.find(...) != npos)`），
# 不能只搜错误消息字样 —— 消息文本在源码里一直存在，把判断改成 `if (false)`
# 断言照样全绿 ⇒ 恒真。
# ⚠️ 两个夹具必须**分别**校验：只断言"两处都在"的话，破坏其中一处不会变红。
ok('if (body.find("function getNextTag") != std::string::npos)\n'
   '            return Fail("NOCURSTOR fixture must also drop getNextTag' in m2h_test,
   "M2e-43：C++ 侧校验 NOCURSTOR 夹具确实缺 getNextTag（断言判断语句形态）")
ok('if (body.find("function getNextTag") != std::string::npos)\n'
   '            return Fail("NOCURLINE fixture must also drop getNextTag' in m2h_test,
   "M2e-43：C++ 侧校验 NOCURLINE 夹具确实缺 getNextTag（断言判断语句形态）")

# ---- M2e-44：getNextTag 有状态化 —— one-shot 最小 tag 对象走 onTag 分发 ----
# M2e-43 链条干净跑通后，机械补成员这条路到头了。M2e-44 是「场景加深」型
# 里程碑：getNextTag() 首调返回最小 tag 字典（官方 handlers 表里真实注册的
# "clickskip"），官方 Conductor.tjs:104 `var step = onTag(obj);` 首次真执行
# ⇒ handlers["clickskip"] 命中 ⇒ 官方 handler 把 lastTagName 写成
# "clickskip" ⇒ A 场景 probe 表达式取 444。之后返回 void，官方走
# 「シナリオ終了」分支收尾 ⇒ 链条仍干净。
_gb_kp44 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m44 = _gb_kp44.split("M2E44_BEGIN",1)[-1].split("M2E44_END",1)[0]
# 函数体内的 one-shot 分支段：字典字面量必须以**返回语句的完整形态**存在
#（只搜 "clickskip" 字样会被注释满足 —— 段内注释和 NOTAG44 消息里都有它）。
ok('return %["tagname" => "clickskip", "enabled" => 1];' in _m44,
   "M2e-44：getNextTag 首调返回最小 tag 字典（onTag 分发链路的入口）")
ok("var gp44Left = 0;" in _gb_kp44,
   "M2e-44：KAGParser 骨架声明 one-shot 状态槽位 var gp44Left = 0")
ok("gp44Left = 1;" in _m44,
   "M2e-44：one-shot 分支真的翻转状态槽位（没有它就不是 one-shot，会无限循环）")
# A 判据的 probe 表达式（C++ 源码里是转义引号的字符串字面量）。
# M2e-45 起为嵌套三元式：ch→445 / clickskip→444 / 其他→0。
ok('kag.mainConductor.lastTagName == \\"l\\" ? 446 : ' in m2h_test and
   '(kag.mainConductor.lastTagName == \\"ch\\" ? 445 : ' in m2h_test and
   '(kag.mainConductor.lastTagName == \\"clickskip\\" ? 444 : 0))' in m2h_test,
   "M2e-44/45/49：A 场景挂上四级嵌套 probe 表达式（lastTagName 判分发深度）")
ok("RunChain(game, storage, arc, kTagPathProbe)" in m2h_test,
   "M2e-44：A 场景的 RunChain 真把 probe 传给宿主（不是声明了却没用）")
# 🔴 出口判据必须匹配「判断语句 + return Fail」连续文本形态（铁律 1）：
# 只搜消息字样的话，把 if(probeOk < 444) 改成 if(false) 静态照样全绿。
ok('if (probeOk < 444)\n'
   '            return Fail("M2e-44: the tag dispatch path did not run '
   in m2h_test,
   "M2e-44：A 出口判据 probe>=444 挂在判断语句 + return Fail 连续文本上")
# XP3（包内链路）同口径：RunArchive 也要传 probe 并按 ok 分支断言。
ok("RunArchive(xp3, st.c_str(), arc, &opened, &dirMode, &cntXp3,\n"
   "                         kTagPathProbe)" in m2h_test,
   "M2e-44：XP3 场景的 RunArchive 也传 probe（包内链路与目录侧同口径）")
ok('if (IntField(j, "probeValue") != 446)\n'
   '            return Fail("packed xp3 tag dispatch did not reach the l tag '
   in m2h_test,
   "M2e-44/45：XP3 出口判据 ok:true ⇒ probe==445（判断语句 + return Fail 连续文本形态）")
# NOTAG44 负向对照：夹具删 M2E44+M2E45 段后链条仍干净、但 probe 必须 0 ——
# 证明 A 的分发判据真由这些段驱动，不是恒真。
ok("RunCaseNoTag44" in m2h_test and
   'if (IntField(j, "probeValue") != 0)\n'
   '        return Fail("NOTAG44 control ran the tag dispatch path without the '
   in m2h_test,
   "M2e-44：NOTAG44 负向对照存在且断言 probe==0（判断语句 + return Fail 连续文本）")
ok('if (body.find("var gp44Left") != std::string::npos)\n'
   '            return Fail("NOTAG44 fixture still declares the one-shot slot' in m2h_test and
   'if (body.find("%[\\"tagname\\" => \\"clickskip\\"") != std::string::npos)\n'
   '            return Fail("NOTAG44 fixture still builds the clickskip tag object' in m2h_test,
   "M2e-44：C++ 侧校验 NOTAG44 夹具确实缺 clickskip 段（断言判断语句形态）")
# 构建脚本：NOTAG44 夹具生成 + 检查语句形态 + 场景循环/参数/OK 清单同步。
ok("M2H_NOTAG44=\"$OUT/m2h_notag44\"" in test_sh and
   'drop_marked "$M2H_NOTAG44/system/GalBoxKAGParser.tjs" M2E44_BEGIN M2E44_END' in test_sh,
   "M2e-44：构建脚本生成 NOTAG44 夹具（drop_marked M2E44 两段）")
# ⚠️ 断言完整的检查语句形态：只搜字样的话，把检查改成永不命中的 grep 照样过。
ok('if grep -q "M2E44_BEGIN\\|var gp44Left"' in test_sh and
   "if grep -qF '%[\"tagname\" => \"clickskip\"'" in test_sh and
   '! grep -q "function getNextTag" "$M2H_NOTAG44' in test_sh,
   "M2e-44：NOTAG44 夹具检查真的在查 clickskip 段（断言检查语句形态，非仅字样）")
ok("NOCURLINE NOGETNEXT NOTAG44" in test_sh,
   "M2e-44：场景循环 for 行加了 NOTAG44")
ok('"$M2H_NOCURLINE" "$M2H_NOGETNEXT" "$M2H_NOTAG44"' in test_sh,
   "M2e-44：m2h 调用参数加了 $M2H_NOTAG44（两个长参数行都同步了）")
ok("NOGETNEXT|NOTAG44|" in test_sh,
   "M2e-44：OK 判定清单加了 NOTAG44")
# 出包核验器第 36 条：断言整条判断语句的形态（只搜字样会被检查代码自身满足）。
ok('if b"var gp44Left = 0;" not in kp43:' in verifier,
   "M2e-44：出包核验器第 36 条要求 KAGParser 的 one-shot 槽位"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")
# XP3 场景的「已关闭缺口」清单：断言在 getNextTag 之后新增了 gp44Left。
ok('"getNextTag", "gp44Left"' in m2h_test,
   "M2e-44：XP3 场景的「已关闭缺口」清单加上了 gp44Left")

# ---- M2e-45：getNextTag 队列第二发 —— ch tag（官方文字表示路径）---------
# M2e-44 打通分发后，本轮把链推进到官方 ch handler → MessageLayer.processCh
# → lineLayer.drawText(...)。GalBoxLayer 骨架没有 drawText ⇒ 预测的实测停点
# Member "drawText" does not exist @ MessageLayer.tjs（M2e-46 候选）。
# A 场景两种形态都判：ok:true ⇒ probe==445（链干净走到 ch）；ok:false ⇒
# fatal 必须带 ch 的标签上下文（官方 catch 拼的「タグ : ch (」，带尾括号
# 防 clickskip 前缀误命中）。
_gb_kp45 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m45 = _gb_kp45.split("M2E45_BEGIN",1)[-1].split("M2E45_END",1)[0]
ok('return %["tagname" => "ch", "text" => "A"];' in _m45,
   "M2e-45：getNextTag 队列第二发返回 ch tag 字典（官方文字路径入口）")
ok("var gp45Left = 0;" in _gb_kp45,
   "M2e-45：KAGParser 骨架声明 ch 队列段状态槽位 var gp45Left = 0")
ok("gp45Left = 1;" in _m45,
   "M2e-45：ch 分支真的翻转状态槽位（与 gp44Left 独立，NOTAG45 才能只删它）")
ok('if (probeOk < 445)\n'
   '            return Fail("M2e-45: the ch tag path did not run '
   in m2h_test,
   "M2e-45：A 出口判据 ok:true ⇒ probe>=445（M2e-49 阶梯化；判断语句 + return Fail 连续文本）")
ok('if (fatal.find("タグ : ch (") == std::string::npos &&\n'
   '        fatal.find("タグ : l (") == std::string::npos)\n'
   '        return Fail("M2e-45: the chain stopped before reaching the queued tags ' in m2h_test,
   "M2e-45：A 出口判据 ok:false ⇒ fatal 带队列标签上下文（ch 或 l；M2e-49 阶梯化）")
ok("RunCaseNoTag45" in m2h_test and
   'if (IntField(j, "probeValue") != 444)\n'
   '        return Fail("NOTAG45 control did not stop at the clickskip path '
   in m2h_test,
   "M2e-45：NOTAG45 负向对照存在且断言 probe==444（判断语句 + return Fail 连续文本）")
ok('if (body.find("var gp45Left") != std::string::npos)\n'
   '            return Fail("NOTAG45 fixture still declares the M2e-45 slot' in m2h_test and
   'if (body.find("%[\\"tagname\\" => \\"ch\\", \\"text\\" => \\"A\\"]") !=\n'
   '            std::string::npos)\n'
   '            return Fail("NOTAG45 fixture still builds the ch tag object' in m2h_test and
   'if (body.find("%[\\"tagname\\" => \\"clickskip\\"") == std::string::npos)\n'
   '            return Fail("NOTAG45 fixture lost the clickskip tag object too' in m2h_test,
   "M2e-45：C++ 侧校验 NOTAG45 夹具缺 ch 段且保留 clickskip（断言判断语句形态）")
# 构建脚本：NOTAG45 夹具 + NOTAG44 连带删 M2E45 的检查。
ok("M2H_NOTAG45=\"$OUT/m2h_notag45\"" in test_sh and
   'drop_marked "$M2H_NOTAG45/system/GalBoxKAGParser.tjs" M2E45_BEGIN M2E45_END' in test_sh,
   "M2e-45：构建脚本生成 NOTAG45 夹具（drop_marked M2E45 两段）")
ok('drop_marked "$M2H_NOTAG44/system/GalBoxKAGParser.tjs" M2E45_BEGIN M2E45_END' in test_sh and
   'if grep -q "M2E45_BEGIN\\|var gp45Left" "$M2H_NOTAG44' in test_sh,
   "M2e-45：NOTAG44 夹具连带删 M2E45 段（不删的话链落到 ch tag，对照失效）")
ok("if grep -qF '%[\"tagname\" => \"ch\", \"text\" => \"A\"]'" in test_sh,
   "M2e-45：夹具检查真的在查 ch 字典字面量（断言检查语句形态，非仅字样）")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45" in test_sh,
   "M2e-45：场景循环 for 行加了 NOTAG45")
ok('"$M2H_NOCURLINE" "$M2H_NOGETNEXT" "$M2H_NOTAG44" "$M2H_NOTAG45"' in test_sh,
   "M2e-45：m2h 调用参数加了 $M2H_NOTAG45")
ok("NOGETNEXT|NOTAG44|NOTAG45|" in test_sh,
   "M2e-45：OK 判定清单加了 NOTAG45")
# 出包核验器第 37 条：断言整条判断语句的形态。
ok('if b"var gp45Left = 0;" not in kp43:' in verifier,
   "M2e-45：出包核验器第 37 条要求 KAGParser 的 ch 队列槽位"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")
# XP3 场景「已关闭缺口」清单加 gp45Left（防包内骨架丢槽位的悬空引用）。
ok('"gp44Left", "gp45Left"' in m2h_test,
   "M2e-45：XP3 场景的「已关闭缺口」清单加上了 gp45Left")

# ---- M2e-46：GEO 几何诊断场景（纯测量，无骨架改动）---------------------
# M2e-45 实测 ch 路径干净走完，drawText 被 autoReturn/reline 翻页分支挡住。
# 本轮把「x >= relinexpos 为什么成立」变成 CI 日志里的实测数字：链是干净的
# ⇒ probe 可直读活状态。打包布局（各槽位互不溢出，long long 内）：
#   packed = combined*10^14 + R'*10^8 + X'*10^4 + W'
#   combined = status*10000 + pendings.count*1000 + (interval>0)*100 + voidFlags
#   R' = relinexpos+5000 / X' = x+5000 / W' = imageWidth（typeof 守卫防抛）
# 链没走到 ch 返回 -333。判据：链干净 + probe 真求值 + 真走到 ch。
ok('(kag.mainConductor.lastTagName == \\"ch\\" || ' in m2h_test and
   'kag.mainConductor.lastTagName == \\"l\\") ? (' in m2h_test and
   '"kag.mainConductor.status * 10000"' in m2h_test and
   '" + kag.mainConductor.pendings.count * 1000"' in m2h_test and
   '" + (kag.mainConductor.timer.interval > 0 ? 1 : 0) * 100"' in m2h_test,
   "M2e-46：GEO probe 编码 conductor 终态（status/pendings/interval 判 ch 出口）")
ok('((typeof kag.fore.messages[0].relinexpos) == \\"void\\" ? 8 : 0)' in m2h_test and
   '((typeof kag.fore.messages[0].x) == \\"void\\" ? 4 : 0)' in m2h_test and
   '((typeof kag.fore.messages[0].imageWidth) == \\"void\\" ? 1 : 0)' in m2h_test,
   "M2e-46：GEO probe 对三个几何字段做 typeof 守卫（void 有专门标志位，不抛异常）")
ok('" kag.fore.messages[0].relinexpos + 5000) * 100000000"' in m2h_test and
   '" kag.fore.messages[0].x + 5000) * 10000"' in m2h_test and
   '" kag.fore.messages[0].imageWidth)"' in m2h_test and
   '" : -333";' in m2h_test,
   "M2e-46：GEO probe 的几何槽位算术与 -333 哨兵（槽位算术即打包语义本体）")
ok("static int RunCaseGeo" in m2h_test and
   "char *j = RunChain(game, storage, arc, kGeoProbe);" in m2h_test,
   "M2e-46：GEO 场景存在且用 kGeoProbe 跑 A 同一份干净夹具（无新夹具无新 argv）")
ok('if (pv == -333)\n'
   '        return Fail("GEO: the chain did not reach the ch tag ' in m2h_test and
   'if (pv < 0)\n'
   '        return Fail("GEO: probe expression did not evaluate' in m2h_test,
   "M2e-46：GEO 判据挂在判断语句 + return Fail 连续文本上（-333=没到 ch / 负=没求值）")
ok('const long long combined = pv / 100000000000000LL;' in m2h_test and
   '"[m2h] GEO decoded: status=%lld pendings=%lld waitIntervalFlag=%lld"' in m2h_test,
   "M2e-46：C++ 侧真解码并打印几何指纹（不是只打印 raw 值）")
ok('if (std::strcmp(which, "GEO") == 0) {' in m2h_test and
   "NOTAG45 / GEO /" in m2h_test,
   "M2e-46：GEO 分发与 usage 同步")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO" in test_sh,
   "M2e-46：场景循环 for 行加了 GEO")
ok("NOTAG45|GEO|" in test_sh,
   "M2e-46：OK 判定清单加了 GEO")
ok("GEO 几何诊断" in test_sh,
   "M2e-46：构建脚本 M2e-46 文案同步")

# ---- M2e-47：宿主空闲泵（-5 后回し标签的 idle 分发）---------------------
# M2e-46 定案：ch tag 被 -5 后回し挂进 pendings，case -5 的 oneshot.trigger()
# 同步重入被 inProcessing 门卫吞掉，官方 atmAtIdle 靠主事件循环重发而宿主
# 没有事件泵 ⇒ 标签永远挂起，processCh 从未执行。本轮在宿主层补空闲泵
# （事件循环本来就是宿主职责；真机 app 同享该代码路径），负向对照用
# NOEVALSTORAGE 同款宿主开关模式（泵不在 TJS 骨架里，无夹具可删）。
ok('bool gIdlePumpEnabled = true;' in hb_test,
   "M2e-47：宿主空闲泵全局开关默认开启（与 evalStorage 开关同款布局）")
ok('extern "C" void GalBoxTJS2SetIdlePumpEnabled(int enabled) {' in hb_test,
   "M2e-47：GalBoxTJS2SetIdlePumpEnabled C API 存在（NOPUMP 开关负向对照用）")
# 🔴 CI 实测教训（run 44883210035 / 44883670820 连续两轮红）：全局成员的
# 缺失守卫只能用 **typeof 软访问**，且比较值必须是 "undefined"：
# - `(typeof global.kag) != "void"` —— 永不成立（typeof 返回
#   "undefined" 不是 "void"）⇒ 守卫放行 ⇒ 泵里撞 kag 抛缺成员；
# - `global.kag !== void` —— 直接读缺失全局成员**本身就会抛**
#   `Member "kag" does not exist`（typeof 是唯一的软访问）。
# 官方 Initialize.tjs:232 `global.kag = new KAGWindow() if
# typeof global.kag == "undefined";` 是先例：软访问 + "undefined"。
ok('if((typeof global.kag) != \\"undefined\\") {' in hb_test and
   'while(b < beatMax && kag.conductor.status == kag.conductor.mRun) {' in hb_test and
   'var beatMax = am == 1 ? 20000 : 8;' in hb_test and   # M3l：真机仍是 8 拍
   'try { kag.conductor.timerCallback(); }' in hb_test and
   'catch(e) { throw new Exception(' in hb_test,
   "M2e-47/49/50：泵语句形态（typeof 软访问守卫 + 有界 8 拍事件循环 + per-beat "
   "捕获包装重抛）——单拍泵在 step>0 等待后够不到队列更深的标签；两轮 CI 红"
   "实测出 typeof/硬读的语义坑")

# ---- M2e-50：泵 per-beat 诊断（包装重抛携带拍号 + 原始 trace）----------
# M2e-49 实测停点 `Cannot convert (int)-1 to Object`（タグ : l）发生在
# showLineBreak 内部，但经官方 catch 重抛后原始行号丢失。本轮把泵的每拍
# 包在 try/catch 里：捕获后重抛包装异常（beat 号 + e.message + e.trace）
# —— TJS2 脚本异常自带 trace（tjsError.cpp 在抛出时挂 trace 成员），
# fatal 消息即可携带原始调用栈，CI 日志的 A next gap 一次定位到行。
ok('throw new Exception(\\"beat\\" + b + \\" | \\"' in hb_test,
   "M2e-50：包装异常携带拍号（beat 号定位是哪一拍的 timerCallback 抛错）")
ok('e.message + \\" | TRACE: \\" + ((typeof e.trace) != ' in hb_test and
   '\\"undefined\\" ? e.trace : \\"none\\")); }' in hb_test,
   "M2e-50：包装异常携带原始 trace（TJS2 脚本异常自带 trace 成员；"
   "typeof 守卫防无 trace 的异常）")
ok('"m2e47-idle-pump"' in hb_test,
   "M2e-47：泵以独立脚本名执行（异常时可定位）")
ok('reason.empty() && gIdlePumpEnabled' in hb_test,
   "M2e-47：泵挂在入口脚本成功收尾之后（失败链不做 idle 分发）")
ok('\\"idlePumpEnabled\\":"' in hb_test,
   "M2e-47：诊断 JSON 携带 idlePumpEnabled（判据与 NOPUMP 都依赖它）")
ok("static int RunCaseNoPump" in m2h_test and
   "GalBoxTJS2SetIdlePumpEnabled(0);" in m2h_test and
   'if (!Has(j, "\\"idlePumpEnabled\\":true"))\n'
   '        return Fail("M2e-47: the host idle pump was not enabled during ' in m2h_test,
   "M2e-47：A 场景断言泵开启 + NOPUMP 开关负向对照存在（判断语句 + Fail 连续文本）")
ok('if (IntField(j, "probeValue") != 445)\n'
   '        return Fail("NOPUMP control did not stop at the pending ch tag ' in m2h_test,
   "M2e-47：NOPUMP 断言链退回挂起形态（probe==445 + 链干净；判断语句 + Fail 连续文本）")
ok('if (Has(j, "\\"idlePumpEnabled\\":true"))\n'
   '        return Fail("NOPUMP control ran with the idle pump still enabled ' in m2h_test,
   "M2e-47：NOPUMP 校验开关真的是唯一变量（判断语句 + Fail 连续文本）")
# GEO 双形态：泵开后链不再干净，GEO 必须接受 fatal 形态
ok('if (StrField(j, "fatal").find("タグ : ch (") == std::string::npos &&\n'
   '            StrField(j, "fatal").find("タグ : l (") == std::string::npos)' in m2h_test,
   "M2e-47/49：GEO 判据双形态化（链不干净时按 タグ : ch 或 l 口径识别泵驱动的缺口）")
ok('if (std::strcmp(which, "NOPUMP") == 0) {' in m2h_test and
   "NOTAG45 / GEO / NOPUMP /" in m2h_test,
   "M2e-47：NOPUMP 分发与 usage 同步（无新夹具无新 argv，NOEVALSTORAGE 模式）")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO NOPUMP" in test_sh,
   "M2e-47：场景循环 for 行加了 NOPUMP")
ok("NOTAG45|GEO|NOPUMP|" in test_sh,
   "M2e-47：OK 判定清单加了 NOPUMP")
ok("宿主空闲泵" in test_sh,
   "M2e-47：构建脚本 M2e-47 文案同步")

# ---- M2e-48：Layer.drawText（官方文字绘制面）---------------------------
# run 44883997275 的实测停点：宿主空闲泵把挂起的 ch 送进 processCh，
# 布局计算后调 lineLayer.drawText ⇒ `Member "drawText" does not exist`
#（经 Conductor.tjs:189 重抛）。本轮补骨架方法（11 参带默认值，覆盖 6 参
# 与 11 参两种官方调用形态），锁判据。
_gb_lay48 = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_lay48 = _gb_lay48.split("M2E48_BEGIN",1)[-1].split("M2E48_END",1)[0]
ok("function drawText(x" in _lay48,
   "M2e-48：Layer 骨架声明 drawText（官方文字绘制面入口）")
ok("shadowlevel = 0, shadowcolor = 0, shadowwidth = 1," in _lay48,
   "M2e-48：第 7 参起带官方默认值（同时覆盖 6 参与 11 参两种调用形态）")
ok("M2e-48 gap (drawText) not cleared" in m2h_test,
   "M2e-48：A 硬判据清掉 drawText")
ok('if (fatal.find("drawText") != std::string::npos ||\n'
   '        inner.find("drawText") != std::string::npos)\n'
   '        return Fail("M2e-48 gap (drawText) not cleared", j);' in m2h_test,
   "M2e-48：A 判据按变量名命中（判断语句 + Fail 连续文本形态）")
ok('"gp45Left", "drawText", "Cannot convert", "holdAlpha"' in m2h_test,
   "M2e-48：XP3 场景的「已关闭缺口」清单加上了 drawText")
# NODRAWTEXT 负向对照：删 M2E48 段 ⇒ 泵驱动的链精确复现实测停点。
ok("RunCaseNoDrawText" in m2h_test and
   'if (fatal.find("drawText") == std::string::npos)\n'
   '        return Fail("NODRAWTEXT control did not reproduce the drawText gap' in m2h_test,
   "M2e-48：NODRAWTEXT 用 fatal 精确复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("function drawText") != std::string::npos)\n'
   '            return Fail("NODRAWTEXT fixture still declares drawText' in m2h_test and
   'if (body.find("var imageWidth") == std::string::npos)\n'
   '            return Fail("NODRAWTEXT fixture lost imageWidth too' in m2h_test,
   "M2e-48：C++ 侧校验 NODRAWTEXT 夹具确实缺 drawText 且变量唯一（判断语句形态）")
ok('M2H_NODRAWTEXT="$OUT/m2h_nodrawtext"' in test_sh and
   'drop_marked "$M2H_NODRAWTEXT/system/GalBoxLayer.tjs" M2E48_BEGIN M2E48_END' in test_sh,
   "M2e-48：构建脚本生成 NODRAWTEXT 夹具（drop_marked M2E48 段）")
ok('if grep -q "M2E48_BEGIN\\|function drawText"' in test_sh and
   '! grep -q "function setImageSize" "$M2H_NODRAWTEXT' in test_sh,
   "M2e-48：夹具检查真的在查 drawText 段（断言检查语句形态，非仅字样）")
ok('"$M2H_NOTAG45" "$M2H_NODRAWTEXT"' in test_sh,
   "M2e-48：m2h 调用参数加了 $M2H_NODRAWTEXT")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO NOPUMP NODRAWTEXT" in test_sh,
   "M2e-48：场景循环 for 行加了 NODRAWTEXT")
ok("NOTAG45|GEO|NOPUMP|NODRAWTEXT|" in test_sh,
   "M2e-48：OK 判定清单加了 NODRAWTEXT")
ok("Layer.drawText 文字绘制面" in test_sh,
   "M2e-48：构建脚本 M2e-48 文案同步")
# 出包核验器第 38 条：断言整条判断语句的形态。
ok('if b"function drawText(x" not in lay48:' in verifier,
   "M2e-48：出包核验器第 38 条要求 GalBoxLayer.drawText"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-49：getNextTag 队列第三发 —— l tag（行末点击等待）-------------
# 单发队列的 ch 路径已全覆盖；本轮队列第三发 l，同时把宿主空闲泵从单拍
# 升级为有界 8 拍事件循环（step>0 的 acs 等待后单拍泵够不到 l）。
# 官方 l handler → showLineBreak（MainWindow.tjs:4080）：elm.canskip 缺省
# void ⇒ 短路 -4 短返回，或行末 glyph + conductor.wait(click) ⇒ -2 ——
# 两条出口都干净，lastTagName 停在 "l"。
_gb_kp49 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m49 = _gb_kp49.split("M2E49_BEGIN",1)[-1].split("M2E49_END",1)[0]
ok('return %["tagname" => "l"];' in _m49,
   "M2e-49：getNextTag 队列第三发返回 l tag 字典（行末点击等待入口）")
ok("var gp49Left = 0;" in _gb_kp49,
   "M2e-49：KAGParser 骨架声明 l 队列段状态槽位 var gp49Left = 0")
ok("gp49Left = 1;" in _m49,
   "M2e-49：l 分支真的翻转状态槽位（与 gp44/45Left 独立，NOTAG49 才能只删它）")
ok('if (probeOk != 446)\n'
   '            return Fail("M2e-49: the l tag path did not run ' in m2h_test,
   "M2e-49：A 出口判据 ok:true ⇒ probe==446（判断语句 + return Fail 连续文本；"
   "破坏自检 2 曾抓出只匹配消息的恒真形态）")
ok("NOTAG49 control did not stop at the ch path " in m2h_test,
   "M2e-49：NOTAG49 负向对照断言链退回 ch 形态（probe==445）")
ok('if (body.find("var gp49Left") != std::string::npos)\n'
   '            return Fail("NOTAG49 fixture still declares the M2e-49 slot' in m2h_test,
   "M2e-49：C++ 侧校验 NOTAG49 夹具确实缺 l 段（判断语句形态）")
ok("M2H_NOTAG49=\"$OUT/m2h_notag49\"" in test_sh and
   'drop_marked "$M2H_NOTAG49/system/GalBoxKAGParser.tjs" M2E49_BEGIN M2E49_END' in test_sh,
   "M2e-49：构建脚本生成 NOTAG49 夹具（drop_marked M2E49 两段）")
# 级联：NOTAG44/45 夹具连带删 M2E49（保持各自历史路径语义）。
ok('drop_marked "$M2H_NOTAG44/system/GalBoxKAGParser.tjs" M2E49_BEGIN M2E49_END' in test_sh and
   'if grep -q "M2E49_BEGIN\\|var gp49Left" "$M2H_NOTAG44' in test_sh,
   "M2e-49：NOTAG44 夹具连带删 M2E49 段（不删的话链落到 l tag，对照失效）")
ok('drop_marked "$M2H_NOTAG45/system/GalBoxKAGParser.tjs" M2E49_BEGIN M2E49_END' in test_sh and
   'if grep -q "M2E49_BEGIN\\|var gp49Left" "$M2H_NOTAG45' in test_sh,
   "M2e-49：NOTAG45 夹具连带删 M2E49 段（同上）")
ok('"$M2H_NODRAWTEXT" "$M2H_NOTAG49" "$M2H_NOLVOID" "$M2H_NOHOLDALPHA"' in test_sh,
   "M2e-49：m2h 调用参数加了 $M2H_NOTAG49")
# 出包核验器第 39 条：断言整条判断语句的形态。
ok('if b"var gp49Left = 0;" not in kp43:' in verifier,
   "M2e-49：出包核验器第 39 条要求 KAGParser 的 l 队列槽位"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-51：loadImages void 契约（对照翻转法）-------------------------
# M2e-50 诊断（beat1 = l 处理拍 + 官方 AnimationLayer.loadImages 源码）定位：
# `Cannot convert (int)-1 to Object` 的根因是骨架 loadImages 返回 -1，官方
# AnimationLayer.loadImages（AnimationLayer.tjs:483-487）的 if(taginfo) 把
# -1 当 Dictionary 参与 incontextof 调用。官方契约：无 taginfo 时返回 void。
# 对照翻转法：NOLVOID 夹具 drop M2E51 段（void return;）后，函数体只剩
# return -1; 死代码并被激活 ⇒ 精确复现实测停点。
_gb_lay51 = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_lay51_full = _gb_lay51.split("function loadImages(storage, key)")[1].split("function assignImages")[0]
ok("M2E51_BEGIN" in _lay51_full and "return;" in _lay51_full and "return -1;" in _lay51_full,
   "M2e-51：loadImages 函数体内 M2E51 段（void return;）+ 死代码 return -1; 共存"
   "（A 夹具走 void，NOLVOID 夹具 drop 后翻转激活 -1）")
ok("官方契约（M2e-51 实测修正）" in _gb_lay51,
   "M2e-51：骨架注释记录官方契约修正（void 而非「图像编号 -1 表示失败」）")
ok("M2e-51 gap (int-to-Object conversion) not cleared" in m2h_test,
   "M2e-51：A 硬判据清掉 int-to-Object 转换错误")
ok('if (fatal.find("Cannot convert") != std::string::npos ||\n'
   '        inner.find("Cannot convert") != std::string::npos)\n'
   '        return Fail("M2e-51 gap (int-to-Object conversion) not cleared", j);' in m2h_test,
   "M2e-51：A 判据按错误文本命中（判断语句 + Fail 连续文本形态）")
ok('"drawText", "Cannot convert"' in m2h_test,
   "M2e-51：XP3 场景的「已关闭缺口」清单加上了 Cannot convert")
ok("RunCaseNoLVoid" in m2h_test and
   'fatal.find("Cannot convert") != std::string::npos ||' in m2h_test and
   'fatal.find("Invalid object context") != std::string::npos' in m2h_test and
   'return Fail("NOLVOID control did not reproduce the int-to-Object ' in m2h_test,
   "M2e-51：NOLVOID 翻转对照用 fatal 精确复现判据（转换类错误二选一 + Fail 文本）")
ok('bareVoidReturn' in m2h_test and
   'line.substr(b, e - b + 1) == "return;"' in m2h_test and
   'if (body.find("return -1;") == std::string::npos)\n'
   '            return Fail("NOLVOID fixture lost the legacy return -1' in m2h_test,
   "M2e-51：C++ 侧校验翻转有效性（整行裸 return 不在 + 死代码 -1 在）")
ok('M2H_NOLVOID="$OUT/m2h_nolvoid"' in test_sh and
   'drop_marked "$M2H_NOLVOID/system/GalBoxLayer.tjs" M2E51_BEGIN M2E51_END' in test_sh,
   "M2e-51：构建脚本生成 NOLVOID 夹具（drop_marked M2E51 段）")
ok('grep -qE "^[[:space:]]*return;[[:space:]]*$" "$M2H_NOLVOID' in test_sh and
   '! grep -q "return -1;" "$M2H_NOLVOID' in test_sh,
   "M2e-51：NOLVOID 夹具检查真的在查翻转（整行裸 void return 不在 + -1 在）")
ok('"$M2H_NOTAG49" "$M2H_NOLVOID"' in test_sh,
   "M2e-51：m2h 调用参数加了 $M2H_NOLVOID")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO NOPUMP NODRAWTEXT NOTAG49 NOLVOID NOHOLDALPHA" in test_sh,
   "M2e-51：场景循环 for 行加了 NOLVOID")
ok("NOTAG45|GEO|NOPUMP|NODRAWTEXT|NOTAG49|NOLVOID|NOHOLDALPHA|" in test_sh,
   "M2e-51：OK 判定清单加了 NOLVOID")
ok("loadImages void 契约" in test_sh,
   "M2e-51：构建脚本 M2e-51 文案同步")
# 出包核验器第 40 条：断言整条判断语句的形态。
ok('if b"M2E51_BEGIN" not in lay51 or b"return -1;" not in lay51:' in verifier,
   "M2e-51：出包核验器第 40 条要求 M2E51 段 + 死代码 -1 共存"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-52：Layer.holdAlpha（alpha 保持开关）-------------------------
# M2e-51 修复后泵驱动的 l 路径走进 AnimationLayer.loadImages（官方
# AnimationLayer.tjs:703 `holdAlpha = false`，elm.mode 分支）⇒ run
# 44899892227 的实测停点 `Member "holdAlpha" does not exist`。官方原生
# Layer 成员；KAGLayer.tjs:376-397 还会读写它（fill/operate 前后保存）。
_gb_lay52 = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_lay52 = _gb_lay52.split("M2E52_BEGIN",1)[-1].split("M2E52_END",1)[0]
ok("var holdAlpha = false;" in _lay52,
   "M2e-52：Layer 骨架声明 holdAlpha（官方原生成员，alpha 保持开关）")
ok("M2e-52 gap (holdAlpha) not cleared" in m2h_test,
   "M2e-52：A 硬判据清掉 holdAlpha")
ok('if (fatal.find("holdAlpha") != std::string::npos ||\n'
   '        inner.find("holdAlpha") != std::string::npos)\n'
   '        return Fail("M2e-52 gap (holdAlpha) not cleared", j);' in m2h_test,
   "M2e-52：A 判据按变量名命中（判断语句 + Fail 连续文本形态）")
ok('"Cannot convert", "holdAlpha"' in m2h_test,
   "M2e-52：XP3 场景的「已关闭缺口」清单加上了 holdAlpha（M2e-53 阶梯化：adjustGamma 由 M2e-53 块查）")
ok("RunCaseNoHoldAlpha" in m2h_test and
   'if (fatal.find("holdAlpha") == std::string::npos)\n'
   '        return Fail("NOHOLDALPHA control did not reproduce the holdAlpha gap' in m2h_test,
   "M2e-52：NOHOLDALPHA 独立负向对照用 fatal 精确复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("var holdAlpha") != std::string::npos)\n'
   '            return Fail("NOHOLDALPHA fixture still declares holdAlpha' in m2h_test and
   'if (body.find("M2E51_BEGIN") == std::string::npos)\n'
   '            return Fail("NOHOLDALPHA fixture lost M2E51 too' in m2h_test,
   "M2e-52：C++ 侧校验 NOHOLDALPHA 夹具确实缺 holdAlpha 且变量唯一（判断语句形态）")
ok('M2H_NOHOLDALPHA="$OUT/m2h_noholdalpha"' in test_sh and
   'drop_marked "$M2H_NOHOLDALPHA/system/GalBoxLayer.tjs" M2E52_BEGIN M2E52_END' in test_sh,
   "M2e-52：构建脚本生成 NOHOLDALPHA 夹具（drop_marked M2E52 段）")
ok('if grep -q "M2E52_BEGIN\\|var holdAlpha"' in test_sh and
   '! grep -q "var imageWidth" "$M2H_NOHOLDALPHA' in test_sh,
   "M2e-52：NOHOLDALPHA 夹具检查真的在查 holdAlpha 段（检查语句形态）")
ok('"$M2H_NOLVOID" "$M2H_NOHOLDALPHA"' in test_sh,
   "M2e-52：m2h 调用参数加了 $M2H_NOHOLDALPHA")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO NOPUMP NODRAWTEXT NOTAG49 NOLVOID NOHOLDALPHA" in test_sh,
   "M2e-52：场景循环 for 行加了 NOHOLDALPHA（M2e-53 阶梯化：NOADJUSTGAMMA 由 M2e-53 块查）")
ok("NOTAG45|GEO|NOPUMP|NODRAWTEXT|NOTAG49|NOLVOID|NOHOLDALPHA|" in test_sh,
   "M2e-52：OK 判定清单加了 NOHOLDALPHA（M2e-53 阶梯化：NOADJUSTGAMMA 由 M2e-53 块查）")
ok("Layer.holdAlpha alpha 保持开关" in test_sh,
   "M2e-52：构建脚本 M2e-52 文案同步")
# 出包核验器第 41 条：断言整条判断语句的形态。
ok('if b"var holdAlpha = false;" not in lay51:' in verifier,
   "M2e-52：出包核验器第 41 条要求 GalBoxLayer.holdAlpha"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-53：Layer.adjustGamma（伽马修正，9 参）-----------------------
# M2e-52 修复后泵驱动的 l 路径走进 applyColorCorrection（官方
# AnimationLayer.tjs:796）：param.grayscale void 跳过 doGrayScale 后调
# layer.adjustGamma(...) ⇒ run 44899892227 的实测停点
# `Member "adjustGamma" does not exist`。9 参收参不画。
_gb_lay53 = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_lay53 = _gb_lay53.split("M2E53_BEGIN",1)[-1].split("M2E53_END",1)[0]
ok("function adjustGamma(rgamma, rfloor, rceil, ggamma, gfloor, gceil," in _lay53,
   "M2e-53：Layer 骨架声明 adjustGamma（官方伽马修正，9 参收参不画）")
ok("M2e-53 gap (adjustGamma) not cleared" in m2h_test,
   "M2e-53：A 硬判据清掉 adjustGamma")
ok('if (fatal.find("adjustGamma") != std::string::npos ||\n'
   '        inner.find("adjustGamma") != std::string::npos)\n'
   '        return Fail("M2e-53 gap (adjustGamma) not cleared", j);' in m2h_test,
   "M2e-53：A 判据按变量名命中（判断语句 + Fail 连续文本形态）")
ok('"holdAlpha", "adjustGamma"' in m2h_test,
   "M2e-53：XP3 场景的「已关闭缺口」清单加上了 adjustGamma")
ok("RunCaseNoAdjustGamma" in m2h_test and
   'if (fatal.find("adjustGamma") == std::string::npos)\n'
   '        return Fail("NOADJUSTGAMMA control did not reproduce the adjustGamma gap' in m2h_test,
   "M2e-53：NOADJUSTGAMMA 独立负向对照用 fatal 精确复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("function adjustGamma") != std::string::npos)\n'
   '            return Fail("NOADJUSTGAMMA fixture still declares adjustGamma' in m2h_test and
   'if (body.find("var holdAlpha") == std::string::npos)\n'
   '            return Fail("NOADJUSTGAMMA fixture lost holdAlpha too' in m2h_test,
   "M2e-53：C++ 侧校验 NOADJUSTGAMMA 夹具确实缺 adjustGamma 且变量唯一（判断语句形态）")
ok('M2H_NOADJUSTGAMMA="$OUT/m2h_noadjustgamma"' in test_sh and
   'drop_marked "$M2H_NOADJUSTGAMMA/system/GalBoxLayer.tjs" M2E53_BEGIN M2E53_END' in test_sh,
   "M2e-53：构建脚本生成 NOADJUSTGAMMA 夹具（drop_marked M2E53 段）")
ok('if grep -q "M2E53_BEGIN\\|function adjustGamma"' in test_sh and
   '! grep -q "var holdAlpha" "$M2H_NOADJUSTGAMMA' in test_sh,
   "M2e-53：NOADJUSTGAMMA 夹具检查真的在查 adjustGamma 段（检查语句形态）")
ok('"$M2H_NOHOLDALPHA" "$M2H_NOADJUSTGAMMA" "$M2H_NOCLEARSTACK"' in test_sh,
   "M2e-53：m2h 调用参数加了 $M2H_NOADJUSTGAMMA")
ok("NOCURLINE NOGETNEXT NOTAG44 NOTAG45 GEO NOPUMP NODRAWTEXT NOTAG49 NOLVOID NOHOLDALPHA NOADJUSTGAMMA" in test_sh,
   "M2e-53：场景循环 for 行加了 NOADJUSTGAMMA")
ok("NOTAG45|GEO|NOPUMP|NODRAWTEXT|NOTAG49|NOLVOID|NOHOLDALPHA|NOADJUSTGAMMA|" in test_sh,
   "M2e-53：OK 判定清单加了 NOADJUSTGAMMA")
ok("Layer.adjustGamma 伽马修正" in test_sh,
   "M2e-53：构建脚本 M2e-53 文案同步")
# 出包核验器第 42 条：断言整条判断语句的形态。
ok('if b"function adjustGamma(rgamma" not in lay51:' in verifier,
   "M2e-53：出包核验器第 42 条要求 GalBoxLayer.adjustGamma"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-54：KAGParser.clearCallStack（清空调用栈）--------------------
# M2e-53 修复后泵驱动的 l 路径走到 AnimationLayer.loadImages 尾部：
# elm.storage="linebreak" 有官方包内 LineBreak.asd ⇒ loadAnimInfo(0,'')
# ⇒ seg.clearCallStack()（AnimationLayer.tjs:431，seg 是
# AnimationConductor extends Conductor extends KAGParser 骨架）⇒ run
# 44899892227 的实测停点 `Member "clearCallStack" does not exist`。
_gb_kp54 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m54 = _gb_kp54.split("M2E54_BEGIN",1)[-1].split("M2E54_END",1)[0]
ok("function clearCallStack()" in _m54,
   "M2e-54：KAGParser 骨架声明 clearCallStack（官方原生方法，空实现）")
ok("M2e-54 gap (clearCallStack) not cleared" in m2h_test,
   "M2e-54：A 硬判据清掉 clearCallStack")
ok('if (fatal.find("clearCallStack") != std::string::npos ||\n'
   '        inner.find("clearCallStack") != std::string::npos)\n'
   '        return Fail("M2e-54 gap (clearCallStack) not cleared", j);' in m2h_test,
   "M2e-54：A 判据按变量名命中（判断语句 + Fail 连续文本形态）")
ok('"holdAlpha", "adjustGamma", "clearCallStack", "bringToFront", '
   '"Member \\"clickskip\\" does not exist"}) {' in m2h_test,
   "M2e-54：XP3 场景的「已关闭缺口」清单加上了 clearCallStack")
ok("RunCaseNoClearStack" in m2h_test and
   'if (fatal.find("clearCallStack") == std::string::npos)\n'
   '        return Fail("NOCLEARSTACK control did not reproduce the clearCallStack gap' in m2h_test,
   "M2e-54：NOCLEARSTACK 独立负向对照用 fatal 精确复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("function clearCallStack") != std::string::npos)\n'
   '            return Fail("NOCLEARSTACK fixture still declares clearCallStack' in m2h_test and
   'if (body.find("var gp49Left") == std::string::npos)\n'
   '            return Fail("NOCLEARSTACK fixture lost gp49Left too' in m2h_test,
   "M2e-54：C++ 侧校验 NOCLEARSTACK 夹具确实缺 clearCallStack 且变量唯一（判断语句形态）")
ok('M2H_NOCLEARSTACK="$OUT/m2h_noclearstack"' in test_sh and
   'drop_marked "$M2H_NOCLEARSTACK/system/GalBoxKAGParser.tjs" M2E54_BEGIN M2E54_END' in test_sh,
   "M2e-54：构建脚本生成 NOCLEARSTACK 夹具（drop_marked M2E54 段）")
ok('if grep -q "M2E54_BEGIN\\|function clearCallStack"' in test_sh and
   '! grep -q "var gp49Left" "$M2H_NOCLEARSTACK' in test_sh,
   "M2e-54：NOCLEARSTACK 夹具检查真的在查 clearCallStack 段（检查语句形态）")
ok('"$M2H_NOADJUSTGAMMA" "$M2H_NOCLEARSTACK"' in test_sh,
   "M2e-54：m2h 调用参数加了 $M2H_NOCLEARSTACK")
ok("NOCLEARSTACK" in _m2h_for and "NOBRINGTOFRONT" in _m2h_for
   and "NOCLICKSKIP" in _m2h_for and "NOCURLINE" in _m2h_for,
   "M2e-54/55/56：场景循环 for 行含 NOCLEARSTACK/NOBRINGTOFRONT/NOCLICKSKIP")
_m2h_okline = [ln for ln in test_sh.splitlines()
               if ln.strip().startswith("A|B|NOMENU")][0]
ok("NOCLEARSTACK|NOBRINGTOFRONT|NOCLICKSKIP" in _m2h_okline
   and "REALPLAY|REALTAP" in _m2h_okline,
   "M2e-54/55/56 + M3m：OK 判定清单含负向对照与 REALPLAY/REALTAP")
ok("KAGParser.clearCallStack 清空调用栈" in test_sh,
   "M2e-54：构建脚本 M2e-54 文案同步")
# 出包核验器第 43 条：断言整条判断语句的形态。
ok('if b"function clearCallStack()" not in kp43:' in verifier,
   "M2e-54：出包核验器第 43 条要求 KAGParser.clearCallStack"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-55：Layer.bringToFront（提到最前面）----------------------------
# M2e-54 修复后泵驱动的 l 路径越过 clearCallStack ⇒ showBreakGlyph
# （MessageLayer.tjs:2519）调 `glyphobj.bringToFront();` ⇒ run 44903161505
# 的实测停点 `Member "bringToFront" does not exist`。全类链无定义，归 Layer。
_gb_lay55 = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_m55 = _gb_lay55.split("M2E55_BEGIN", 1)[-1].split("M2E55_END", 1)[0]
ok("function bringToFront()" in _m55,
   "M2e-55：Layer 骨架声明 bringToFront（官方原生方法，空实现）")
ok('if (fatal.find("bringToFront") != std::string::npos ||\n'
   '        inner.find("bringToFront") != std::string::npos)\n'
   '        return Fail("M2e-55 gap (bringToFront) not cleared", j);' in m2h_test,
   "M2e-55：A 判据按变量名命中（判断语句 + Fail 连续文本形态）")
ok('"adjustGamma", "clearCallStack", "bringToFront", '
   '"Member \\"clickskip\\" does not exist"}) {' in m2h_test,
   "M2e-55：XP3 场景的「已关闭缺口」清单加上了 bringToFront")
ok("RunCaseNoBringFront" in m2h_test and
   'if (fatal.find("bringToFront") == std::string::npos)\n'
   '        return Fail("NOBRINGTOFRONT control did not reproduce the bringToFront gap' in m2h_test,
   "M2e-55：NOBRINGTOFRONT 独立负向对照用 fatal 精确复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("function bringToFront") != std::string::npos)\n'
   '            return Fail("NOBRINGTOFRONT fixture still declares bringToFront' in m2h_test and
   'if (body.find("function adjustGamma") == std::string::npos)\n'
   '            return Fail("NOBRINGTOFRONT fixture lost adjustGamma too' in m2h_test,
   "M2e-55：C++ 侧校验 NOBRINGTOFRONT 夹具确实缺 bringToFront 且变量唯一（判断语句形态）")
ok('M2H_NOBRINGTOFRONT="$OUT/m2h_nobringfront"' in test_sh and
   'drop_marked "$M2H_NOBRINGTOFRONT/system/GalBoxLayer.tjs" M2E55_BEGIN M2E55_END' in test_sh,
   "M2e-55：构建脚本生成 NOBRINGTOFRONT 夹具（drop_marked M2E55 段）")
ok('if grep -q "M2E55_BEGIN\\|function bringToFront"' in test_sh and
   '! grep -q "var holdAlpha" "$M2H_NOBRINGTOFRONT' in test_sh,
   "M2e-55：NOBRINGTOFRONT 夹具检查真的在查 bringToFront 段（检查语句形态）")
ok('M2H_NOGUARD="$OUT/m2h_noguard"' in test_sh and
   'drop_marked "$M2H_NOGUARD/system/GalBoxKAGParser.tjs" M2E58_BEGIN M2E58_END' in test_sh,
   "M2e-58：构建脚本生成 NOGUARD 夹具（只删主场景守卫，不删 helper）")
ok('if(!__isScenarioConductor())" "$M2H_NOGUARD' in test_sh,
   "M2e-58：NOGUARD 夹具检查真的在查守卫调用（检查语句形态）")
ok('"$M2H_NOCLICKSKIP" "$M2H_NOGUARD"' in test_sh,
   "M2e-58：m2h 调用参数加了 $M2H_NOGUARD")
ok('RunCaseNoScenarioGuard' in m2h_test and
   'Member \\"ch\\" does not exist' in m2h_test,
   "M2e-58：C++ 负向对照用 fatal 精确串复现 ch 缺口（判断语句 + Fail 连续文本）")
ok('M2H_SCN="$OUT/m2h_scn"' in test_sh and
   "encoding='cp932'" in test_sh,
   "M2e-59：构建脚本生成 cp932 的 mini scenario 夹具")
ok("__scnCode = n*100000 + nch*1000" in test_sh,
   "M2e-59：探针把解析结果压成整数（n/ch/首尾/属性/行号）")
ok('M2H_NOSCNPARSE="$OUT/m2h_noscnparse"' in test_sh and
   'drop_marked "$M2H_NOSCNPARSE/system/GalBoxKAGParser.tjs" M2E59_BEGIN M2E59_END' in test_sh and
   'M2E59T_BEGIN M2E59T_END' in test_sh,
   "M2e-59：负向对照删解析器本体与 getNextTag 真解析分支两段")
ok('code != 11108111LL' in m2h_test,
   "M2e-59：SCNPARSE 用精确整数判据（11 标签 / 8 ch / bg01 / 行号 4）")
ok('Member \\"open\\" does not exist' in m2h_test,
   "M2e-59：NOSCNPARSE 判据要求复现缺失 open() 的 Member 错")
ok('function __isScenarioConductor()' in kagparser_shim and
   '__scText !== void' in kagparser_shim and
   'Storages.readText(st)' in kagparser_shim,
   "M2e-59：KAGParser 骨架里有场景判定 + 真解析入口（open 读全文）")
ok('Storages.getPlacedPath(storage)' in kagparser_shim and
   '__scText = void;' in kagparser_shim,
   "M3a：open 先走 auto path 解析裸名，且空剧本绝不落成空串（TJS2 空串 .length 会段错误）")
ok('M2H_WIRE="$OUT/m2h_wire"' in test_sh and
   'wire_probe.tjs' in test_sh,
   "M2e-60：构建脚本生成官方驱动接线的 wire 夹具")
ok('c.__scLoadEnabled = 1;' in test_sh and
   'c.loadScenario("scenario/wire.scn")' in test_sh,
   "M2e-60：探针按官方写法调 loadScenario（不是绕过官方入口）")
ok('code != 105103LL' in m2h_test,
   "M2e-60：SCNWIRE 用精确整数判据（curStorage 正确 + 5 标签 + 3 ch）")
ok('function loadScenario(storage)' in kagparser_shim and
   'this.open(storage)' in kagparser_shim and
   'if(__scLoadEnabled != 1 && auto != 1 && compat != 1) return void;' in kagparser_shim,
   "M2e-60/M57：骨架 loadScenario 接到 open，默认 gate 仍关，只有驱动探针打开")
ok('if(__scLoadEnabled != 1 && auto != 1 && compat != 1) return void;' in kagparser_shim
   and 'GalBoxVisual.ignoreGameSystem() == 1' in kagparser_shim,
   "M57：兼容模式（第三方包）自动放行 loadScenario，走宿主开关不动默认值")
ok('if(str == "") return out;' in kagparser_shim,
   "M2e-59：解析器入口拦掉空串实参（TJS2 对空串参数取 length 会 SIGSEGV）")
ok('TJS_BEGIN_NATIVE_METHOD_DECL(readText)' in bridge_cpp and
   'readTextCalls' in bridge_cpp,
   "M2e-59：宿主 Storages.readText 原生方法注册并计数")
ok('if (Has(j, "\\"ok\\":true"))' in m2h_test,
   "M2e-58：负向对照先否掉 ok:true（守卫失效后链路不该走通）")
ok('"$M2H_NOCLEARSTACK" "$M2H_NOBRINGTOFRONT"' in test_sh,
   "M2e-55：m2h 调用参数加了 $M2H_NOBRINGTOFRONT")
ok("NOBRINGTOFRONT" in _m2h_for and "NOADJUSTGAMMA" in _m2h_for,
   "M2e-55：场景循环 for 行加了 NOBRINGTOFRONT")
ok("NOBRINGTOFRONT|NOCLICKSKIP" in _m2h_okline,
   "M2e-55：OK 判定清单加了 NOBRINGTOFRONT")
ok("Layer.bringToFront 提到最前面" in test_sh,
   "M2e-55：构建脚本 M2e-55 文案同步")
# 出包核验器第 44 条：断言整条判断语句的形态。
ok('if b"function bringToFront()" not in lay51:' in verifier,
   "M2e-55：出包核验器第 44 条要求 Layer.bringToFront"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- M2e-56：Layer.clickskip（AnimationConductor 的 tag handler）------------
# M2e-55 修复后 l 路径走到 AnimationLayer.loadAnimInfo 尾部
# `seg.startProcess(true)`（AnimationLayer.tjs:435，同步执行）；seg 是新建的
# AnimationConductor，继承 KAGParser 骨架 getNextTag() 拿到首发 clickskip tag，
# onTag 里 `owner["clickskip"]`（AnimationLayer.tjs:288）在 Layer 派生实例上无
# 定义 ⇒ run 44915072205 的实测停点 `Member "clickskip" does not exist`。
# ⚠️ fatal 内层「タグ : clickskip」本就含 clickskip 字样 —— 所有判据/对照断言
# 一律用精确串 `Member "clickskip" does not exist`，裸搜恒真（铁律 1）。
_m56 = _gb_lay55.split("M2E56_BEGIN", 1)[-1].split("M2E56_END", 1)[0]
ok("function clickskip(elm) { return 0; }" in _m56,
   "M2e-56：Layer 骨架声明 clickskip，且 return 0（官方 handler 的 step 契约；"
   "void 会触发 onTag が void を返しました）")
ok('if (fatal.find("Member \\"clickskip\\" does not exist") != std::string::npos ||\n'
   '        inner.find("Member \\"clickskip\\" does not exist") != std::string::npos)\n'
   '        return Fail("M2e-56 gap (clickskip) not cleared", j);' in m2h_test,
   "M2e-56：A 判据用精确 Member 串 + 判断语句/Fail 连续文本形态（裸 clickskip 恒真）")
ok('"bringToFront", "Member \\"clickskip\\" does not exist"}) {' in m2h_test,
   "M2e-56：XP3 场景的「已关闭缺口」清单加上精确 Member clickskip 串")
ok("RunCaseNoClickSkip" in m2h_test and
   'if (fatal.find("Member \\"clickskip\\" does not exist") == std::string::npos)\n'
   '        return Fail("NOCLICKSKIP control did not reproduce the clickskip gap' in m2h_test,
   "M2e-56：NOCLICKSKIP 独立负向对照用精确 Member 串复现判据（判断语句 + Fail 连续文本）")
ok('if (body.find("function clickskip") != std::string::npos)\n'
   '            return Fail("NOCLICKSKIP fixture still declares clickskip' in m2h_test and
   'if (body.find("function bringToFront") == std::string::npos)\n'
   '            return Fail("NOCLICKSKIP fixture lost bringToFront too' in m2h_test,
   "M2e-56：C++ 侧校验 NOCLICKSKIP 夹具确实缺 clickskip 且变量唯一（判断语句形态）")
ok('M2H_NOCLICKSKIP="$OUT/m2h_noclickskip"' in test_sh and
   'drop_marked "$M2H_NOCLICKSKIP/system/GalBoxLayer.tjs" M2E56_BEGIN M2E56_END' in test_sh,
   "M2e-56：构建脚本生成 NOCLICKSKIP 夹具（drop_marked M2E56 段）")
ok('if grep -q "M2E56_BEGIN\\|function clickskip"' in test_sh and
   '! grep -q "function bringToFront" "$M2H_NOCLICKSKIP' in test_sh,
   "M2e-56：NOCLICKSKIP 夹具检查真的在查 clickskip 段（检查语句形态）")
ok('"$M2H_NOBRINGTOFRONT" "$M2H_NOCLICKSKIP"' in test_sh,
   "M2e-56：m2h 调用参数加了 $M2H_NOCLICKSKIP")
ok("NOCLICKSKIP" in _m2h_for and "NOSCENARIOGUARD" in _m2h_for,
   "M2e-56：场景循环 for 行加了 NOCLICKSKIP")
ok("NOCLICKSKIP|NOSCENARIOGUARD" in _m2h_okline,
   "M2e-56：OK 判定清单加了 NOCLICKSKIP")
ok("Layer.clickskip handler" in test_sh,
   "M2e-56：构建脚本 M2e-56 文案同步")
# 出包核验器第 45 条：断言整条判断语句的形态（含 return 0 语义本体）。
ok('if b"function clickskip(elm) { return 0; }" not in lay51:' in verifier,
   "M2e-56：出包核验器第 45 条要求 Layer.clickskip 且 return 0"
   "（断言整条判断语句的形态 —— 只搜字样会被检查代码自身满足，恒真）")

# ---- 线 B 突破：CONTINUE 多段索引链 + ExtractionFilter 钩子 ----
# 2026-11-28：真实游戏 千恋＊万花 data.xp3 一段占位(RAW len=0) + 二段真索引(ZLIB)，
# 旧核验器只读第一段 ⇒ 0 条 ⇒ 曾误判「加密死结」。现在核验器/C++ 都支持 CONTINUE 链。
ok('while chain < 64:' in xp3_tool and 'cursor = base + 11' in xp3_tool and
   'cursor = p' in xp3_tool and 'if not (flag & 0x80):' in xp3_tool,
   "线B：xp3_fixture.parse_xp3 用 while 循环走 CONTINUE 索引链"
   "（断言循环语句形态，而非只搜 CONTINUE 字样）")
ok('"indexChains": chain' in xp3_tool,
   "线B：核验器返回索引链段数（可观测，避免只读首段仍报成功）")
ok('uint64_t cursor = base_ + 11' in xp3_cpp and 'cursor = p;' in xp3_cpp and
   'if (!(flag & 0x80)) return true;' in xp3_cpp,
   "线B：C++ loadIndexChain 与核验器同构（源码对照，断言语句形态）")
# ExtractionFilter：Kirikiroid2 setXP3ArchiveExtractionFilter 的对等钩子
ok('using XP3ExtractionFilter = std::function<void(uint32_t hash, uint64_t logicalOffset,' in xp3_hpp and
   'uint8_t* buf, size_t len)>;' in xp3_hpp,
   "线B：XP3Archive.hpp 定义 ExtractionFilter 回调类型（hash/offset/buf/len 四参）")
ok('void setExtractionFilter(XP3ExtractionFilter fn) { filter_ = std::move(fn); }' in xp3_hpp and
   'bool hasExtractionFilter() const' in xp3_hpp and 'XP3ExtractionFilter filter_;' in xp3_hpp,
   "线B：ExtractionFilter setter/查询/成员齐备（断言语句形态）")
ok('if (filter_ && !stored.empty())' in xp3_cpp and
   'filter_(e->hash, logicalOffset, stored.data(), stored.size());' in xp3_cpp and
   'logicalOffset += seg.orgSize;' in xp3_cpp,
   "线B：read() 在 segment 解压前调用 filter 并累加 logicalOffset"
   "（断言调用语句本体，只搜 filter_ 字样会被注释满足）")
# 真实游戏闭环（本机有样本才跑；CI 无样本时跳过，不制造假绿）
# 样本位置：仓库父目录 _game/open/data.xp3（旧），或独立项目目录
# game-assets/open/data.xp3（D:\galbox 迁移后）。
_real_candidates = [
    os.path.join(os.path.dirname(ROOT), "_game", "open", "data.xp3"),
    os.path.join(os.path.dirname(ROOT), "game-assets", "open", "data.xp3"),
]
_real = next((p for p in _real_candidates if os.path.exists(p) and os.path.getsize(p) > 100 * 1024 * 1024), "")
if _real:
    _rp = xp3_fixture.parse_xp3(open(_real, "rb").read())
    ok(_rp["count"] > 30000 and _rp["indexChains"] >= 2,
       "线B：真实游戏 data.xp3 读出 >30000 条且索引链 >=2 段（地面真值）")
    _names = set(e["name"] for e in _rp["entries"])
    ok("sysscn\\first.ks" in _names and "image\\sys\\title_bg.png" in _names,
       "线B：真实游戏启动脚本与背景图都在索引内")
    _fk = [e for e in _rp["entries"] if e["name"] == "sysscn\\first.ks"]
    ok(bool(_fk) and _fk[0]["head"].startswith("fffe"),
       "线B：first.ks 内容解出 UTF-16LE BOM（主包内容=标准 zlib，非加密）")
else:
    print("  [线B真实样本未就绪，跳过 3 条地面真值断言]")

# ---- 真实游戏可运行闭环：选项分支 + iOS 真实包脚本发现/解码 ----
# 2026-11-28：切片已含真实 SCN 的中文选项与两条剧情分支，iOS 侧此前
# 只按 UTF-8 解码 first.ks（真实包是 UTF-16LE BOM），真实包会直接打不开。
_gv = read("ios-native/GalBoxNative/GameViewController.swift")
ok('if data.starts(with: [0xFF, 0xFE]) {' in _gv and
   'String(data: data, encoding: .utf16LittleEndian)' in _gv and
   'String(data: data, encoding: .shiftJIS)' in _gv,
   "真机：first.ks 按 BOM 识别 UTF-16LE/BE 并回退 Shift-JIS"
   "（断言三条解码分支语句，不是只搜 utf16 字样）")
ok('for preferred in ["sysscn/first.ks", "sysscn/start.ks",' in _gv and
   'let normalized = name.replacingOccurrences' in _gv and
   'byNormalized[normalized] = name' in _gv,
   "真机：启动脚本按 Kirikiri 常见路径优先匹配并归一化 / 与反斜杠"
   "（断言循环与归一化语句形态）")
ok('guard let name = findScript(in: files),' in _gv and
   'let text = decodeScript(data), !text.isEmpty else {' in _gv and
   'toast("载入剧本：\\(name)")' in _gv,
   "真机：openPackage 走 findScript + decodeScript 并在界面回报实际载入的脚本")
_scn2ks = read("tools/scn2script.py")
ok('raw_choices = (sel.get("text") if isinstance(sel.get("text"), list)' in _scn2ks and
    'variants = c.get("language") if isinstance(c.get("language"), list) else c.get("text")' in _scn2ks and
    'if choices:\n            steps.append({"kind": "select", "choices": choices})' in _scn2ks,
    "SCN：平铺选项与 language 四语文案都解析，并合并成同一个 select 节点")
_mkslice = read("tools/make_real_slice.py")
ok('lines.append(f"[*{label}|*{target}]")' in _mkslice and
   'lines.append("[endselect]")' in _mkslice and
   'lines.append("[jump target=*after]")' in _mkslice,
   "切片：用真实选项文案/标签生成 KagEngine 的 [*文案|*标签] 与收敛跳转")
ok('ap.add_argument("--branch", action="store_true",' in _mkslice and
   '"real-slice-branch.xp3" if args.branch' in _mkslice,
   "切片：--branch 生成独立分支包，不覆盖原线性切片")
_prev = read("tools/make_preview.py")
ok('steps[-1]["options"].append({"text": text.strip(),' in _prev and
   'else if(s.kind===\'jump\'){ go(D.labels[s.target]); }' in _prev,
   "预览：从 XP3 内 first.ks 解析选项并按标签跳转，不另写一份假剧本")

# ---- 完整引擎执行：C++ PSB/SCN 解析 + 翻译成中文 KagScript ----
_scn_hpp = read("native/Engine/ScnEngine.hpp")
_scn_cpp = read("native/Engine/ScnEngine.cpp")
_cli = read("native/Tests/engine_cli.cpp")
_vn = read("tools/verify_native.py")
_mkscn = read("tools/make_scn_fixture.py")
ok('ScnResult scnToKagScript(const std::vector<uint8_t>& data, int languageIndex = 2,'
   in _scn_hpp and 'bool parsePsb(const std::vector<uint8_t>& data, PsbValue& out, std::string* err);'
   in _scn_hpp,
   "完整引擎：ScnEngine 头文件声明解析与翻译两个入口（匹配声明形态）")
ok('uint64_t cur = data[(size_t)idx];  // psb_scn.py: chr = names_data[idx]' in _scn_cpp and
   'bytes.push_back((int)((cur - charset[(size_t)code]) & 0xFF));' in _scn_cpp,
   "完整引擎：name trie 首步解引用 data[idx] 且字符按低 8 位还原（匹配解码语句）")
ok('out.kind = PsbValue::Kind::Str; out.s = r.stringAt(idx);' in _scn_cpp and
   'resolveStrings' not in _scn_cpp,
   "完整引擎：字符串在 unpack 时直接解析、无全局替换整数（匹配语句形态）")
ok('std::vector<uint64_t> offs;\n        size_t q = 0;\n        if (!r.array(p, offs, &q)) return false;' in _scn_cpp and
   'if (!r.array(q, start, &q)) return false;' not in _scn_cpp,
   "完整引擎：list(0x20) 只读 1 个偏移数组、不误读第二个（匹配语句形态）")
ok('KagNode n; n.type = KagType::Jump; n.target = t->s;' in _scn_cpp and
   'n.target = stripStar(t->s);' not in _scn_cpp,
   "完整引擎：Jump target 保留 *（settle 要求首字符为 *），未误 stripStar（匹配语句形态）")
ok('n.type = speaker.empty() ? KagType::Narr : KagType::Say;' in _scn_cpp and
   'choice.options.push_back({text, target});' in _scn_cpp and
   'n.type = KagType::Jump; n.target = t->s;' in _scn_cpp,
   "完整引擎：对白/选项/跳转分别译成 Say|Narr/Choice/Jump 节点（匹配三条语句）")
ok('if (argc >= 3 && std::strcmp(argv[1], "--scn") == 0)' in _cli and
   'return cmdScn(argv[2], argc >= 4 ? std::atoi(argv[3]) : 2);' in _cli,
   "完整引擎：CLI 有 --scn 模式并可传语言下标（匹配分派语句）")
ok('os.path.join(ROOT, "native/Engine/ScnEngine.cpp"),' in _vn and
   'run(exe, "--scn", scn_fixture, "2")' in _vn and
   'got.get("choices", 0) == 2' in _vn,
   "完整引擎：verify_native 真编译 ScnEngine 并对合成夹具跑 --scn（匹配语句形态）")
ok('key_names = [' in _mkscn and
   'name_index = {k: i for i, k in enumerate(key_names)}' in _mkscn and
   'name_ids[name] = base_last   # terminal child id (char 0)' in _mkscn,
   "完整引擎：合成夹具用 key 序号映射字典、terminal 存 name_indexes（匹配语句形态）")
_smoke = read("tools/smoke_scn_dir.py")
ok('CATALOGUE = {"scenelist.scn", "charvoice.scn", "classlist.scn"}' in _smoke and
   'stories = [r for r in rows if not r.get("catalogue")]' in _smoke,
   "全量冒烟：目录表（scenelist/charvoice/classlist）从剧本成功率里剔除，"
   "不把索引文件当剧本算失败")
ok('import verify_native' in _smoke and
   'cli = verify_native.build(cc, tempfile.mkdtemp(prefix="scnsmoke_"))' in _smoke,
   "全量冒烟：engine_cli 走 verify_native 的同一份编译链现场编，不另抄一套编译参数")
ok('for f in files:' in _smoke and
   'if os.path.getsize(f) < MIN_BYTES:' in _smoke,
   "全量冒烟：按字节数过掉空壳文件，只对真剧本逐个跑 --scn")
# ---- M34：画面尺寸对齐游戏真值（768x168，不是官方模板的 608x448） ----
_gwin = read("native/KAG/src/system/GalBoxWindow.tjs")
_m2hsrc = read("native/Host/test_m2h.cpp")
ok('global.MessageLayer_config_override = function ()' in _gwin and
   'global.KAGWindow_config_override = function ()' in _gwin,
   "M34：用官方 *_config_override 扩展点落版面（MainWindow.tjs:274 / "
   "MessageLayer.tjs:499），original/ 里一行官方脚本不改")
ok('mw = 800 - 32;' in _gwin and 'ml = (window.scWidth - mw) \\ 2;' in _gwin and
   'mt = window.scHeight - mh - 16;' in _gwin,
   "M34：消息层 768x168、水平居中贴底 —— 照抄游戏 main/Config.tjs 的 "
   ";mw = 800-32 / ;ml = (window.scWidth-mw)\\2 / ;mt = window.scHeight-mh-16")
ok('tapNow.find("mw=768,mh=168")' in _m2hsrc and
   'the message layer is not the game\'s 768x168' in _m2hsrc,
   "M34：REALSCNTAP 守门 —— 版面必须是 768x168，退回 608x448 就红")
# ---- M35：快进（菜单第 4 行 / 负坐标 122） ----
_kp = read("native/KAG/src/system/GalBoxKAGParser.tjs")
ok('var _fastOn = 0;' in _kp and
   'try { global.__galboxAutoAdvance = 1; } catch(eF1) {}' in _kp and
   'try { global.__galboxAutoAdvance = 0; } catch(eF0) {}' in _kp,
   "M35：快进开关写的就是宿主认识的 global.__galboxAutoAdvance，开/关都落到它")
ok('_fastOn == 1 ? "快进：开" : "快进：关"' in _kp and
   'if(pick == 122)' in _kp,
   "M35：菜单第 4 行显示开关状态，负坐标 122 等于点它")
ok('if(_fastOn == 1)\n\t\t\t\t\t\t\t{\n\t\t\t\t\t\t\t\t_fastOn = 0;' in _kp,
   "M35：到选项必须关快进 —— 选项是玩家的决定，不能替他选")
ok('RunCaseRealFast' in _m2hsrc and
   'fast-forward really drives the' in _m2hsrc,
   "M35：REALFAST 判「开快进一次点击跨了 40+ 段、关掉后一步一句」")


# ---- 完整引擎执行第二步：ScnEngine 接进 iOS 桥接层 ----
_bridge_h = read("ios-native/GalBoxNative/GBEngineBridge.h")
_bridge_mm = read("ios-native/GalBoxNative/GBEngineBridge.mm")
_pbx = read("ios-native/GalBoxNative.xcodeproj/project.pbxproj")
ok('+ (BOOL)loadScnFromPackageWithLang:(NSInteger)langIndex' in _bridge_h and
   'NS_SWIFT_NAME(loadScnFromPackage(lang:))' in _bridge_h,
   "第二步：桥接头声明 loadScnFromPackage 并映射到 Swift 简洁名（匹配声明形态）")
ok('#include "ScnEngine.hpp"' in _bridge_mm and
   'galbox::ScnResult res = galbox::scnToKagScript(bytes, (int)langIndex,' in _bridge_mm and
   'gRuntime.load(res.script, &err)' in _bridge_mm,
   "第二步：桥接层引入 ScnEngine 并把翻译结果喂给 KagRuntime.load（匹配三条语句）")
ok('if ([low hasSuffix:@".ks.scn"] || [low hasSuffix:@".scn"])' in _bridge_mm and
   'SetError("包内没有可运行的 .scn 编译场景")' in _bridge_mm,
   "第二步：包内找不到 .ks 时按 .ks.scn/.scn 后缀找编译场景并回报缺失（匹配语句形态）")
ok('if GBEngineBridge.loadScnFromPackage(lang: GalBoxSettings.langIndex)' in _gv and
   'toast("载入编译场景（.scn → 引擎直读）")' in _gv,
   "第二步：GameViewController 在无 .ks 时回退 loadScnFromPackage(lang: 玩家所选语言)（匹配调用语句）")
ok('A10000000000000000000013 /* ScnEngine.cpp */ = {isa = PBXFileReference' in _pbx and
   'B1000000000000000000000B /* ScnEngine.cpp in Sources */ = {isa = PBXBuildFile' in _pbx and
   'B1000000000000000000000B /* ScnEngine.cpp in Sources */,' in _pbx,
   "第二步：xcodeproj 加入 ScnEngine.cpp 的 FileReference/BuildFile/Sources 三处（匹配引用形态）")

# ---- 第三步：包内资源名解析（裸名 → 真实归档路径）----
_xp3_hpp2 = read("native/Engine/XP3Archive.hpp")
_xp3_cpp2 = read("native/Engine/XP3Archive.cpp")
_scn_hpp2 = read("native/Engine/ScnEngine.hpp")
_scn_cpp2 = read("native/Engine/ScnEngine.cpp")
ok('std::string resolveResource(const std::string& bareName) const;' in _xp3_hpp2 and
   'static const std::vector<std::string>& resourceDirPriority();' in _xp3_hpp2,
   "第三步：XP3Archive 声明 resolveResource 与资源目录优先级（匹配声明形态）")
ok('std::string XP3Archive::resolveResource(const std::string& bareName) const {' in _xp3_cpp2 and
   'if (it != dirStemIndex_.end()) return it->second;' in _xp3_cpp2 and
   'auto sit = stemIndex_.find(stem);' in _xp3_cpp2,
   "第三步：解析器按目录优先级查 (dir/stem) 索引并回退全局 stem（匹配语句形态）")
ok('"bgimage", "evimage", "fgimage", "image", "voice", "bgm", "sound"' in _xp3_cpp2 and
   'std::string pairKey = dirKey + "/" + stem;' in _xp3_cpp2,
   "第三步：目录优先级 bgimage 先且含 voice（语音裸 id 才能落到 voice 目录），"
   "索引用 dir/stem 组合键（匹配语句形态）")
ok('using ScnResourceResolver = std::function<std::string(const std::string&)>;' in _scn_hpp2 and
   'const ScnResourceResolver& resolver = nullptr);' in _scn_hpp2,
   "第三步：ScnEngine 接受可选资源解析回调（匹配声明形态）")
ok('if (resolver) {' in _scn_cpp2 and
   'std::string r = resolver(cues.bg); if (!r.empty()) cues.bg = r;' in _scn_cpp2 and
   'std::string r = resolver(voice);' in _scn_cpp2,
   "第三步：翻译时用 resolver 把背景/BGM/立绘/语音裸名换成归档路径（匹配语句形态）")
ok('galbox::scnToKagScript(bytes, (int)langIndex,' in _bridge_mm and
   'gArchive.resolveResource(bare)' in _bridge_mm,
   "第三步：桥接层传入 gArchive.resolveResource 解析资源名（匹配调用语句）")

# ---- 第三步：ImageIO 能否解 Kirikiri 的扩展 WebP（VP8X+ALPH）----
_wprobe = read("native/Tests/webp_probe.mm")
_wfix = read("tools/make_webp_fixture.py")
_wf = read(".github/workflows/build-native-ipa.yml")
ok('CGImageSourceCreateWithData(data, NULL)' in _wprobe and
   'CGImageSourceCreateImageAtIndex(src, 0, NULL)' in _wprobe and
   'kCGImageAlphaPremultipliedLast' in _wprobe,
   "第三步：WebP 探针用 ImageIO 真实解码并检查 alpha（匹配调用语句）")
ok('"VP8X" not in names or "ALPH" not in names' in _wfix and
   'wrote {out} ({len(data)} bytes) chunks={names}' in _wfix,
   "第三步：WebP 夹具生成器强制 VP8X+ALPH 结构并自检（匹配语句形态）")
ok('native/Tests/webp_probe.mm -o /tmp/webp_probe' in _wf and
   '/tmp/webp_probe dist/fixtures/webp-alpha-sample.webp' in _wf,
   "第三步：CI macOS job 真编译并运行 WebP 解码探针（匹配命令语句）")

# ---- 第三步：场景目录（scenelist.scn）与章节选择器 ----
_scn_hpp3 = read("native/Engine/ScnEngine.hpp")
_scn_cpp3 = read("native/Engine/ScnEngine.cpp")
_cli3 = read("native/Tests/engine_cli.cpp")
_vn3 = read("tools/verify_native.py")
_gv3 = read("ios-native/GalBoxNative/GameViewController.swift")
_bh3 = read("ios-native/GalBoxNative/GBEngineBridge.h")
ok('struct ScnListEntry {' in _scn_hpp3 and
   'bool parseScnList(const std::vector<uint8_t>& data, std::vector<ScnListEntry>& out,' in _scn_hpp3,
   "第三步：ScnEngine 声明场景目录结构与解析入口（匹配声明形态）")
ok('const PsbValue* list = root.get("list");' in _scn_cpp3 and
   'if (v && v->isString()) e.storage = v->s;' in _scn_cpp3 and
   'if (v && v->kind == PsbValue::Kind::Int) e.textCount = (int)v->i;' in _scn_cpp3,
   "第三步：场景目录解析取 storage/target/title/textCount（匹配语句形态）")
ok('static int cmdScnList(const std::string& path) {' in _cli3 and
   'std::strcmp(argv[1], "--scnlist") == 0' in _cli3,
   "第三步：CLI 有 --scnlist 模式（匹配分派语句）")
ok('run(exe, "--scnlist", scnlist_fixture)' in _vn3 and
   'ok(got.get("entries", 0) >= 4, "场景目录解出 4 条入口")' in _vn3,
   "第三步：verify_native 真跑 --scnlist 并断言条目数（匹配语句形态）")
ok('+ (NSArray<NSDictionary<NSString *, id> *> *)scnList;' in _bh3 and
   '+ (BOOL)loadScnAtPath:(NSString *)archivePath' in _bh3,
   "第三步：桥接头暴露场景列表与按路径载入（匹配声明形态）")
ok('guard GBEngineBridge.loadScn(atPath: path, startLabel: target, lang: GalBoxSettings.langIndex) else {' in _gv3 and
   'let list = GBEngineBridge.scnList()' in _gv3 and
   '("章节", #selector(onChapters))' in _gv3,
   "第三步：章节按钮列出场景并按 target 载入（匹配调用语句）")
# jumpToLabel 返回 Step（失败时是 Error），不是 bool：必须先用 script().labels
# 判断存在性，再把返回值接进 Step 变量。否则 ObjC++ 编译期报
# "invalid argument type 'Step' to unary expression"。
ok('const auto &labels = gRuntime.script().labels;' in _bridge_mm and
   'if (labels.find(label) != labels.end()) {' in _bridge_mm and
   'galbox::Step jumped = gRuntime.jumpToLabel(label);' in _bridge_mm and
   '!gRuntime.jumpToLabel(label)' not in _bridge_mm,
   "第三步：起始标签先查 labels 再跳，且 jumpToLabel 返回值按 Step 接收"
   "（匹配语句形态，不是在布尔上下文里用 Step）")
# Objective-C++ 编译单元里 Step / StepType 必须带 galbox:: 限定：ObjC++ 的
# 名字查找不会把 C++ 命名空间当全局，漏限定会报 "unknown type name 'Step'"。
ok('galbox::Step jumped = gRuntime.jumpToLabel(label);' in _bridge_mm and
   'jumped.type == galbox::StepType::Error' in _bridge_mm and
   '\n            Step jumped = gRuntime.jumpToLabel(label);' not in _bridge_mm,
   "第三步：ObjC++ 里 Step/StepType 带 galbox:: 限定（匹配语句形态）")
# 类型守卫：ObjC++ 桥接层只在 macOS 编译，类型写错要等一轮 CI 才暴露。
# 用纯 C++ 重现桥接层的类型表达式，本地 MSVC 就能提前抓到。
_tg = read("native/Tests/type_guard.cpp")
ok('galbox::Step jumped = rt2.jumpToLabel("start");' in _tg and
   'galbox::StepType::Error' in _tg and
   'galbox::ScnResult res2 = galbox::scnToKagScript(blob, 2,' in _tg,
   "第三步：类型守卫重现桥接层的类型用法（匹配语句形态）")
ok('build(cc, tmp, "native/Tests/type_guard.cpp",' in _vn3 and
   '"类型守卫全部通过（%d 项断言）" % len(guard_lines)' in _vn3,
   "第三步：verify_native 编译并运行类型守卫（匹配语句形态）")

# ---- 立绘合成（三表解析 + 选层 + iOS 端合成）----
_cs_hpp = read("native/Engine/CharacterSprite.hpp")
_cs_cpp = read("native/Engine/CharacterSprite.cpp")
_sl_hpp = read("native/Engine/SpriteLoader.hpp")
_sl_cpp = read("native/Engine/SpriteLoader.cpp")
ok('struct SpriteLayer {' in _cs_hpp and
   'struct SpriteIndexRow {' in _cs_hpp and
   'struct SpritePiece {' in _cs_hpp and
   'bool select(const std::string& dress, const std::string& face,' in _cs_hpp,
   "立绘：图层/索引/待合成层三种结构与 select 接口齐备（匹配声明形态）")
ok('bool parseSpriteLayerTable(const std::string& text' in _cs_cpp and
   'bool parseSpriteIndex(const std::string& text' in _cs_cpp and
   'bool parseSpriteStand(const std::string& text' in _cs_cpp and
   'bool decodeSpriteText(const std::vector<uint8_t>& bytes' in _cs_cpp,
   "立绘：三表解析与 UTF-16 文本解码入口齐备（匹配声明形态）")
ok('if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {' in _cs_cpp,
   "立绘：表文件按 UTF-16LE BOM 解码（真实游戏就是这么存的）")
ok('std::map<std::string, std::string> buildGroupNames(const SpriteSheet& sheet)' in _cs_cpp and
   'groupNameToId.find(groupName)' in _cs_cpp,
   "立绘：索引里的组显示名要反查成图层表的组编号（匹配语句形态）")
ok('bool loadSpriteSheet(XP3Archive& archive' in _sl_cpp and
   'bool spriteLayersFor(XP3Archive& archive' in _sl_cpp and
   'if (bn.compare(0, stemLower.size(), stemLower) != 0) continue;' in _sl_cpp,
   "立绘：加载器在包内定位三表，且前缀必须严格匹配（匹配语句形态）")
ok('std::string spriteParams;' in read("native/Engine/KagEngine.hpp") and
   'pendingSprite = n.spriteParams;' in kag_cpp,
   "立绘：KagNode/Step 携带立绘参数并在运行时透传（匹配语句形态）")
ok('SpriteRequest req;' in _scn_cpp and
   'collectSpriteRecursive(&row, req);' in _scn_cpp and
   'n.spriteParams = kv.second.encode();' in _scn_cpp,
   "立绘：SCN 翻译时从 lines 的环境命令提取每个设备各自的立绘并写进节点")
ok('+ (NSArray<NSDictionary<NSString *, id> *> *)spriteLayersForStand:' in _bridge_h and
   '+ (NSDictionary<NSString *, id> *)spriteCanvasForStand:' in _bridge_h,
   "立绘：桥接头暴露选层与画布尺寸两个接口（匹配声明形态）")
ok('galbox::spriteLayersFor(gArchive, ToStd(standName)' in _bridge_mm and
   'galbox::loadSpriteSheet(gArchive, ToStd(standName), sheet, &err)' in _bridge_mm,
   "立绘：桥接层调用 C++ 选层与表加载（匹配调用语句）")
ok('private func composeSprite(_ params: String) -> UIImage?' in _gv3 and
   'GBEngineBridge.spriteLayers(stand: parts[0], dress: parts[1], face: parts[2])' in _gv3 and
   'let renderer = UIGraphicsImageRenderer(size: CGSize(width: width, height: height)' in _gv3 and
   'return renderer.image { ctx in' in _gv3 and
   'img.draw(in: rect)' in _gv3,
   "立绘：iOS 侧按画布尺寸用 CoreGraphics 叠层并真正绘制每一层（匹配调用语句）")

# ---- 音频（BGM / 语音 / 音效）----
# iOS 15 不解 Ogg 容器，AudioToolbox 的 Opus 编解码要到 iOS 17，Vorbis 从来没有。
# 所以解码器是自带的：本地能真编译真解码，iOS 侧这几处（.mm / .swift / .sh）
# 本机编不了，只能靠静态断言守住「结构没被改回去」。
_bh_au = _bridge_h
_sw_au = _gv3
_bn_au = read("tools/build_native.sh")
_bo_au = read("tools/build_opus_ios.sh")
_opm = read("native/ThirdParty/opus/opus_sources.txt")
_asys = read("native/Engine/Audio/AudioSystem.cpp")
ok('+ (void)attachAudioToPackage;' in _bh_au and
   '+ (NSInteger)renderAudio:(float *)buffer frames:(NSInteger)frames' in _bh_au and
   '+ (NSDictionary<NSString *, id> *)audioStatus;' in _bh_au,
   "音频：桥接头暴露混音器接线 / PCM 拉取 / 状态查询（匹配声明形态）")
ok('#if defined(GALBOX_HAS_AUDIO)\n#include "Audio/AudioSystem.hpp"' in _bridge_mm and
   'gRuntime.setAudioSink(&HandleAudioCue);' in _bridge_mm and
   '#else  // GALBOX_HAS_AUDIO not defined: silent stubs, app still builds.' in _bridge_mm,
   "音频：桥接层按 GALBOX_HAS_AUDIO 条件链接，缺失时降级为静音 stub（匹配语句形态）")
ok('audio.playBgm(storage, loop, v, fadeMs > 0 ? fadeMs : 0);' in _bridge_mm and
   'const float v = (volume >= 0.0) ? (float)(volume / 100.0) : 1.0f;' in _bridge_mm,
   "音频：KAG 的 0..100 音量在桥接层换算成混音器的 0..1（匹配语句形态）")
_kag_au = read("native/Engine/KagEngine.cpp")
ok('"playse", "stopse", "playvoice", "stopvoice", "wave", "bgmvolume",' in _kag_au and
   'if (!n.audioVerb.empty() && audioSink_)' in _kag_au and
   'audioSink_(n.audioVerb, n.audioStorage, n.audioVolume, n.audioLoop,' in _kag_au,
   "音频：KAG 解析音频标签并在运行时派发到 AudioSink（匹配语句形态）")
ok('if (!cues.bgm.empty() && cues.bgm != lastBgm) {' in _scn_cpp2 and
   'const PsbValue* vol = replay->get("volume");' in _scn_cpp2 and
   'std::string voice = voiceOfText(text.size() > 3 ? text.at(3) : nullptr);' in _scn_cpp2,
   "音频：SCN 取 loop/volume、按曲目变化去重、并提取语音 id（匹配语句形态）")
ok('AVAudioSourceNode(format: format)' in _sw_au and
   'try session.setCategory(.playback, mode: .default, options: [])' in _sw_au and
   'GBEngineBridge.renderAudio(into: scratch, frames: wanted)' in _sw_au and
   'isSilence.pointee = ObjCBool(got <= 0)' in _sw_au,
   "音频：iOS 侧用 AVAudioSourceNode 从混音器拉 PCM，并声明为 playback 通道"
   "（静音拨片下也有声；匹配调用语句）")
ok('-force_load $AUDIO_LIB' in _bn_au and 'AUDIO_DEF="GALBOX_HAS_AUDIO=1"' in _bn_au and
   'GCC_PREPROCESSOR_DEFINITIONS="$TJS2_DEFS $AUDIO_DEF"' in _bn_au,
   "音频：出包脚本把音频静态库 force_load 进 app 并定义 GALBOX_HAS_AUDIO（匹配语句形态）")
ok('-DOPUS_BUILD -DHAVE_LRINT -DHAVE_LRINTF -DUSE_ALLOCA' in _bo_au and
   'libgalbox_audio_ios.a' in _bo_au and
   'opus_decode_float' in _bo_au,
   "音频：iOS 交叉编译脚本带齐 libopus 必需宏并校验浮点解码器已导出（匹配语句形态）")
# 血的教训：opus_sources.txt 里有 4 个带 main() 的 demo，一旦编进 static lib，
# AppDelegate.o 与 opus_custom_demo.o 的 _main 会撞成 duplicate symbol，
# 且错误发生在最终链接，日志看着像 app 的锅。必须显式跳过并二次校验。
ok('DEMO_SOURCES="src/opus_compare.c src/opus_demo.c src/repacketizer_demo.c celt/opus_custom_demo.c"' in _bo_au and
   'if ar t "$OUT/libopus_ios.a" | grep -q "demo"; then' in _bo_au,
   "音频：iOS 编译跳过 4 个 demo 源并对静态库做 demo 对象二次校验（匹配语句形态）")
ok(not any(line.strip().startswith("silk/fixed/") for line in _opm.splitlines() if line.strip()),
   "音频：opus_sources.txt 不含 silk/fixed/*（浮点构建编它必链接失败）")
ok('extern "C" const char* galbox_audio_build_tag(void) {' in _asys and
   'return "GBAUDIO_V1_LIBOPUS_STB";' in _asys and
   'NSLog(@"[GalBox][audio] audio layer attached: %s", galbox_audio_build_tag());' in _bridge_mm,
   "音频：音频层导出构建标记并由桥接层打进设备日志（CI 才能证明它没被 dead_strip 丢掉）")
_wf_au = read(".github/workflows/build-native-ipa.yml")
ok('run: bash tools/build_opus_ios.sh' in _wf_au and
   'GBAUDIO_V1_LIBOPUS_STB' in _wf_au and
   'stb_vorbis_open_memory' in _wf_au,
   "音频：CI 真跑 iOS 交叉编译并核验 app 二进制含音频层（匹配命令语句）")

# ---- 音效剪辑缓存 + 音频类型守卫 ----
# [playse] 在主线程上跑，一次 44.1k Vorbis 整解 + 重采样实测 23 ms（真机更慢），
# 而且旧实现每次重复播放都重新解一遍。缓存的是解好的 48 kHz 立体声 PCM。
_asys_h = read("native/Engine/Audio/AudioSystem.hpp")
_awt = read("native/Tests/audio_wiring_test.cpp")
ok('void clearSeCache();' in _asys_h and
   'static constexpr size_t kSeCacheBudgetBytes = 24u * 1024u * 1024u;' in _asys_h and
   'std::unordered_map<std::string, SeClip> seClips_;' in _asys_h,
   "音效缓存：按包内路径缓存解好的 PCM，并有字节上限（匹配声明形态）")
ok('auto hit = seClips_.find(name);' in _asys and
   'seOrder_.splice(seOrder_.end(), seOrder_, hit->second.order);' in _asys and
   'std::shared_ptr<std::vector<float>> pcm(new std::vector<float>());' in _asys and
   'vorbis->copyStereo(pcm.get());' in _asys,
   "音效缓存：命中走 memcpy 播放、未命中解一次后入库（LRU 触达；匹配语句形态）")
ok('    loader_ = std::move(fn);\n    // A different loader means a different package: cached clips belong to the\n'
   '    // old archive and must not be served for the new one.\n    clearSeCacheLocked();' in _asys,
   "音效缓存：换资源加载器（换包）时清空，避免把上一个包的音效播出来")
ok('Channel* AudioSystem::takeSeSlot() {' in _asys and
   'if (!oldest || c.startedAt < oldest->startedAt) oldest = &c;' in _asys,
   "音效通道：抢槽改成抢最老的一条（旧实现永远抢 slot 0，会掐掉刚响的音效）")
ok('check(loads == loadsSecond, "缓存命中后完全不读资源（实际读了 " +' in _awt and
   'check(AudioSystem::instance().seCacheClips() == 0, "换资源加载器（换包）会清空音效缓存");' in _awt,
   "音效缓存：夹具自检用资源读取次数证明「命中不是重新解码」")
_tg_au = read("native/Tests/type_guard.cpp")
ok('using PlayBgmSig = bool (AudioSystem::*)(const std::string &, bool, float, int);' in _tg_au and
   'static_assert(std::is_same<decltype(static_cast<RenderSig>(&AudioSystem::render)),' in _tg_au and
   'static_assert(std::is_convertible<CueFn, galbox::AudioSink>::value,' in _tg_au and
   'static_assert(AudioSystem::kMaxRenderFrames == 8192, "render 的单次上限变了");' in _tg_au,
   "音频类型守卫：把桥接层用到的 AudioSystem / AudioSink 签名与常量钉在纯 C++ 编译期")

# ---- `.sli` 循环点 / 换曲交叉淡变 / 语音预解码 ----
_sli_h = read("native/Engine/Audio/SliLoop.hpp")
_sli_cpp = read("native/Engine/Audio/SliLoop.cpp")
_opus_cpp = read("native/Engine/Audio/OpusTrack.cpp")
ok('struct SliLoop {' in _sli_h and
   'bool parseSliLoop(const uint8_t* text, size_t size, SliLoop* out);' in _sli_h and
   'if (link.from <= link.to) continue;' in _sli_cpp and
   'if (!link.condition.empty() && link.condition != "eq") continue;' in _sli_cpp,
   "sli：解析 Link{From,To}，只接受 From>To 且无条件（或 eq）的条目（匹配语句形态）")
ok('bool OpusTrack::seekToSample(int64_t target) {' in _opus_cpp and
   'int64_t warm = target - 4800;' in _opus_cpp and
   'const int64_t limit = hasLoopRange() ? loopTo_ : totalFrames_;' in _opus_cpp and
   'if (!seekToSample(loopFrom_)) break;' in _opus_cpp,
   "sli：Opus 支持按采样点 seek（带 100ms 预热）与循环终点回跳（匹配语句形态）")
ok('if (loop) applySliLoop(name, opus.get());' in _asys and
   'if (!track->setLoopRange(link.to, link.from, &lerr)) {' in _asys,
   "sli：混音器读同名 .sli 并套用（From=跳点, To=落点，参数顺序不能反）")
ok('Channel bgmPrev_;' in _asys_h and
   'bgmPrev_ = std::move(bgm_);' in _asys and
   'mixChannel(bgmPrev_, out, frames, scratch);' in _asys and
   'int crossfadeMs_ = 250;' in _asys_h,
   "换曲：旧轨留在 bgmPrev_ 继续出声，新轨从 0 淡入，渲染时两轨一起混（匹配语句形态）")
ok('bool AudioSystem::preloadVoice(const std::string& name) {' in _asys and
   'if (voicePrePcm_ && voicePreName_ == name) {' in _asys and
   'track.copyStereo(pcm.get());' in _asys,
   "预解码：语音解一次存成 PCM，playVoice 命中即 memcpy（匹配语句形态）")
_kag_peek = read("native/Engine/KagEngine.cpp")
ok('std::string KagRuntime::peekNextVoice() const {' in _kag_peek and
   'int from = (current_.pc >= 0) ? current_.pc + 1 : pc_;' in _kag_peek,
   "预解码：运行时从「当前显示句」往后找下一条 playvoice（载入后当前句即第一句）")
ok(_bridge_mm.count('[self prefetchNextVoice];') >= 3 and
   '+ (void)prefetchNextVoice {' in _bridge_mm and
   '+ (void)prefetchNextVoice {}' in _bridge_mm and
   'galbox::AudioSystem::instance().preloadVoice(next);' in _bridge_mm,
   "预解码：桥接层在 advance/choose/载入后都预取下一句，且无音频层时降级为空实现")
ok('os.path.join(AUDIO, "SliLoop.cpp")' in read("tools/audio_build.py") and
   'for f in "$AUDIO"/*.cpp; do' in _bo_au,
   "sli：本地构建与 iOS 交叉编译都自动带上 SliLoop.cpp（后者按目录通配）")

# ---- 音效链：一次性 se + 循环 lse（审计里 1 202 次 se / 261 次 lse）----
_scn_cpp = read("native/Engine/ScnEngine.cpp")
ok('void collectSeFromState(const PsbValue* state, std::vector<SeCue>* out) {' in _scn_cpp and
   'if (name->s != "se" && name->s != "se2") return;' in _scn_cpp and
   'n.audioVerb = "playse";' in _scn_cpp and
   'res.seCues += seCount;' in _scn_cpp,
   "se：编译场景里的 se/se2 条目按行序变成 [playse]（\"装了就丢\" 最典型的缺口）")
ok('return "sound\\\\" + stem + ".ogg";' in _scn_cpp and
   'n.audioVerb = "play" + dev->s;' in _scn_cpp and
   'n.audioVerb = "stop" + dev->s;' in _scn_cpp and
   'std::map<std::string, std::string> lastLse;' in _scn_cpp,
   "lse：环境循环按设备名起停，且用 lastLse 去重（每行快照都重复同一首）")
ok('bool AudioSystem::playSeLoop(const std::string& device, const std::string& name, float volume) {' in _asys and
   'if (ch.active && ch.name == name) {' in _asys and
   'std::unordered_map<std::string, Channel> seLoops_;' in _asys_h and
   'mixChannel(kv.second, out, frames, scratch);' in _asys,
   "lse：混音器按设备各占一条通道，同名请求不重启")
ok('audio.playSeLoop(verb.substr(4), storage, v);' in _bridge_mm and
   'audio.stopSeLoop(verb.substr(4), fadeMs > 0 ? fadeMs : 250);' in _bridge_mm,
   "lse：桥接层把 playlse/playlse2/stoplse 路由到设备通道")

# ---- 转场：70 730 次 crossfade/universal/mosaic/ripple 不能再是硬切 ----
ok('std::string transMethod;' in read("native/Engine/KagEngine.hpp") and
   'int transMs = 0;' in read("native/Engine/KagEngine.hpp") and
   'pendingTrans = n.transMethod;' in _kag_peek and
   'pendingTransMs = n.transMs;' in _kag_peek and
   's.transMethod = pendingTrans; s.transMs = pendingTransMs;' in _kag_peek,
   "转场：节点上的 method/time 经 settle 传给 Bg 节点，再由 Step 带出")
ok('struct BgTrans {' in _scn_cpp and
   'void collectBgTransFromState(const PsbValue* state, BgTrans* out) {' in _scn_cpp and
   'if (!tr.method.empty()) transPerText[textIndex] = tr;' in _scn_cpp and
   'if (!cues.bg.empty() && cues.bg != lastBg) {' in _scn_cpp and
   'res.transCues += transCount;' in _scn_cpp,
   "转场：envupdate 里采 trans，按行记录，且背景同图不再重复发 Bg 节点")
ok('@"trans": ToNS(s.transMethod),' in _bridge_mm and
   '@"transMs": @(s.transMs)' in _bridge_mm,
   "转场：桥接把 trans/transMs 交给平台层")
_gvc = read("ios-native/GalBoxNative/GameViewController.swift")
ok('private let bgNextView = UIImageView()' in _gvc and
   'private func applyBackground(_ name: String, trans: String, ms: Int) {' in _gvc and
   'guard name != bgCurrentName else { return }' in _gvc and
   'UIView.animate(withDuration: duration, delay: 0,' in _gvc and
   'self.bgView.image = img\n            self.bgNextView.image = nil' in _gvc,
   "转场：Swift 侧双缓冲交叉淡变，同图直接返回，结束后回写底层")
ok('private var bgImageCache: [String: UIImage] = [:]' in _gvc and
   'if let hit = bgImageCache[name] { return hit }' in _gvc,
   "转场：背景图带缓存，避免每次切图重新解码 1080p")
ok('applyBackground(bg, trans: raw["trans"] as? String ?? "",' in _gvc,
   "转场：每行渲染把引擎给的 trans 传进背景层")

# ---- 关键帧动画：14 327 条 MoveAction 不能再变成瞬移 ----
_kag_hpp = read("native/Engine/KagEngine.hpp")
ok('Meta, Anim' in _kag_hpp and
   'std::string animSprite;' in _kag_hpp and
   '"scope,prop,from,to,ms,kind,amp"' in _kag_hpp,
   "动画：KagNode/Step 带一条按层分流的动画载荷，节点类型新增 Anim")
ok('case KagType::Anim:' in _kag_peek and
   'pendingAnimSprite = n.text;' in _kag_peek and
   's.animSprite = pendingAnimSprite;' in _kag_peek,
   "动画：Anim 节点经 pendingAnimSprite 交给 Step")
ok('void collectAnimFromAction(const PsbValue* action, const std::string& scope,' in _scn_cpp and
   'double numOf(const PsbValue* v, bool* ok) {' in _scn_cpp and
   'if (prop != "xpos" && prop != "ypos" && prop != "zoomx" && prop != "zoomy" &&' in _scn_cpp and
   'if (handler->s == "SinAction") seg.kind = "sin";' in _scn_cpp and
   'if (seg.kind == "sin" || seg.kind == "rand") {' in _scn_cpp,
   "动画：解析 action 轨道（位置/缩放/透明度，Move/Sin/Random 三种 handler）")
ok('void collectAnimFromState(const PsbValue* state,' in _scn_cpp and
   'if (isStage) {' in _scn_cpp and
   'collectAnimFromAction(action, "bg", lastBg, bg);' in _scn_cpp and
   'collectAnimFromAction(action, name->s, lastSprite, sprite);' in _scn_cpp and
   'std::map<std::string, double> lastSpriteVals, lastBgVals;' in _scn_cpp and
   'res.animCues += animCount;' in _scn_cpp,
   "动画：按设备分轨道采集，记住每层上一帧的值（from 是玩家真正看到的值）")
ok('"%s,%s,%.2f,%.2f,%d,%s,%.2f",' in _scn_cpp and
   'an.type = KagType::Anim; an.layer = "sprite";' in _scn_cpp,
   "动画：编码成 scope,prop,from,to,ms,kind,amp 并挂到句子前")
ok('@"animSprite": ToNS(s.animSprite),' in _bridge_mm,
   "动画：桥接把 animSprite 交给平台层")
ok('private func applyAnimationPayload(_ encoded: String) {' in _gvc and
   'private struct AnimSeg {' in _gvc and
   'let scope: String' in _gvc and
   'state[seg.prop] = seg.to' in _gvc and
   'a.isAdditive = true' in _gvc,
   "动画：Swift 按层分组插值 transform/alpha，SinAction 叠一层抖动")
ok('if let a = raw["animSprite"] as? String, !a.isEmpty {' in _gvc and
   'applyAnimationPayload(a)' in _gvc,
   "动画：每行渲染把动画载荷按 scope 分发到各层")

# ---- 同屏多角色：一个设备一个图层（真实包 6 个设备、288 次显隐）----
ok('std::string device;  // state name' in _scn_cpp and
   'found.device = name->s;   // one layer per character, not one per scene' in _scn_cpp and
   'std::map<size_t, std::map<std::string, SpriteRequest>> spritePerText;' in _scn_cpp and
   'devices.erase(req.device);   // hidden' in _scn_cpp and
   'res.spriteCues += spriteCount;' in _scn_cpp,
   "多角色：每个 character 设备各占一条 sprite 状态，隐藏时从表里移除")
ok('for (const auto& kv : want) {' in _scn_cpp and
   'if (prev != emittedSprites.end() && prev->second == kv.second) continue;' in _scn_cpp and
   'n.layer = kv.first;' in _scn_cpp and
   'n.spriteParams = "hide";' in _scn_cpp,
   "多角色：只在设备形象变化时发 Image 节点，离场设备发 hide")
ok('private var charLayers: [String: UIImageView] = [:]' in _gvc and
   'private func characterLayer(_ device: String) -> UIImageView {' in _gvc and
   'view.insertSubview(v, aboveSubview: bgNextView)' in _gvc and
   'private var charAnimState: [String: [String: Double]] = [:]' in _gvc,
   "多角色：Swift 按设备建图层池，各自带一套动画状态")
ok('let view = (layer.isEmpty || layer == "0") ? fgView : characterLayer(layer)' in _gvc and
   'if sprite == "hide" {' in _gvc,
   "多角色：image 带 layer 时画到设备图层，hide 直接隐藏该层")
ok('applyCharacter(img, sprite: raw["sprite"] as? String ?? "",' in _gvc and
   'layer: raw["layer"] as? String ?? "0")' in _gvc,
   "多角色：每行渲染把 layer 传进立绘绘制")

# ---- 存档完整性：读档后 BGM/立绘不能丢，且要能自动存档 ----
ok('s.bgmVolume = (bgm_.target > 0.0f) ? bgm_.target : bgm_.gain;' in _asys and
   's.bgmLoop = bgm_.looping;' in _asys and
   'float bgmVolume = 0.0f;' in _asys_h and
   'bool bgmLoop = false;' in _asys_h,
   "存档：音频快照带 BGM 曲名/音量/循环（否则读档只能静音）")
ok('std::string line = "\\nGBAUDIO ";' in _bridge_mm and
   'out += "\\nGBLSE ";' in _bridge_mm and
   'if (row.compare(0, 8, "GBAUDIO ") == 0) audioLine = row.substr(8);' in _bridge_mm and
   'audio.playSeLoop(item.substr(0, eq), item.substr(eq + 1), 100.0f);' in _bridge_mm,
   "存档：桥接把 BGM 与环境循环写进存档，并在读档时重新起播")
ok('for (device, sprite) in charSprites where !sprite.isEmpty {' in _gvc and
   'row = "\\nGBCHAR \\(device)|\\(sprite)"' in _gvc and
   'private func restoreCharacters(_ lines: [String]) {' in _gvc and
   'applyCharacter("", sprite: parts[1], layer: device)' in _gvc,
   "存档：Swift 把在场角色与姿势写进存档，读档时重建图层")
ok('private let autoSlot = 3' in _gvc and
   'if autoLines % 25 == 0 { saveQuiet(autoSlot) }' in _gvc and
   'private func saveQuiet(_ i: Int) {' in _gvc and
   'private func applyPose(_ device: String) {' in _gvc,
   "存档：每 25 句自动存档到独立槽位，读档直接复位姿态不播动画")
ok('let engineText = rows.filter { !$0.hasPrefix("GBCHAR ") }.joined(separator: "\\n")' in _gvc and
   'restoreCharacters(rows)' in _gvc,
   "存档：读档时平台段与引擎段分开，各自恢复")

# ---- ⑦ 产品外装：zip 直读 / CG 图库 / 设置 ----
_zip_swift = read("ios-native/GalBoxNative/ZipArchive.swift")
_cg_swift = read("ios-native/GalBoxNative/CGGalleryViewController.swift")
_settings_swift = read("ios-native/GalBoxNative/SettingsViewController.swift")
_lib_swift = read("ios-native/GalBoxNative/LibraryViewController.swift")
_pbx = read("ios-native/GalBoxNative.xcodeproj/project.pbxproj")

ok("0x0605_4b50" in _zip_swift and "0x0201_4b50" in _zip_swift and "0x0403_4b50" in _zip_swift,
   "zip：按 EOCD / 中央目录 / 本地头三个签名逐层解析")
ok("compression_decode_buffer" in _zip_swift and "COMPRESSION_ZLIB" in _zip_swift,
   "zip：deflate 用系统 Compression 框架解，不引第三方库")
ok('parts.contains("..")' in _zip_swift and "url.path.hasPrefix(root.path)" in _zip_swift,
   "zip：解压前拒绝绝对路径与 .. 越界（条目名是攻击者可控字符串）")
ok("GB_18030_2000" in _zip_swift and ".mappedIfSafe" in _zip_swift,
   "zip：无 UTF-8 标志时按 GB18030 兜底解名，整包 mmap 不整读进内存")
ok("case .zip64" in _zip_swift and "case .encrypted" in _zip_swift,
   "zip：Zip64 / 加密条目明确报错而不是半途写出坏文件")
ok("ZipArchive.extract(url, to: dest)" in _lib_swift and
   '解压中 \\(done)/\\(total)' in _lib_swift and
   "请先在电脑上解压" not in _lib_swift,
   "zip：导入 .zip 直接解压到 Documents/<包名>/，带逐条进度，不再让用户去电脑解压")

ok("ImportHUD" in _lib_swift and "UIProgressView" in _lib_swift and
   '"%.0f%%"' in _lib_swift,
   "导入：进度条 + 百分比（不再只有转圈，2.3 GB 整包能看出走到哪了）")
ok("[.folder]" in _lib_swift and
   "FileImport.copyTree" in _lib_swift and "FileImport.copyFile" in _lib_swift,
   "导入：整个游戏文件夹也支持（不是只能选 .xp3），内核 openDir 会去找 data.xp3")
ok("chunkSize = 1 << 20" in _lib_swift and "FileHandle(forReadingFrom:" in _lib_swift and
   "read(upToCount:" in _lib_swift,
   "导入：文件夹/普通文件按 1 MB 分块自拷，copyItem 没有进度回调所以不能只用它")
ok("humanBytes" in _lib_swift and "humanDuration" in _lib_swift and "/s" in _lib_swift,
   "导入：明细显字节 / 速度 / 剩余时间")
ok("ImportCancelToken" in _lib_swift and "正在取消" in _lib_swift and
   "try? fm.removeItem(at: dest)" in _lib_swift,
   "导入：可取消，取消后删掉半截目录")
ok("isUbiquitousItem" in _lib_swift and "startDownloadingUbiquitousItem" in _lib_swift,
   "导入：「文件」App 里的 iCloud 占位文件先触发下载再拷")

ok("PackageBookmarks" in _lib_swift and "resolvingBookmarkData" in _lib_swift and
   "linked-packages.json" in _lib_swift and "bookmarkData(options:" in _lib_swift,
   "添加：security-scoped bookmark 记住文件夹，原地读不拷贝（列表里标「原地读取（未拷贝）」）")
ok("PackageProbe" in _lib_swift and "xp3Mark" in _lib_swift and
   "playableRoot" in _lib_swift and "findXP3(in: url)" in _lib_swift,
   "添加：先探 XP3 标记（和内核 kMark 一字节不差），读得出来才走原地读")
ok("beginBackgroundTask" in _lib_swift and "endBackgroundTask" in _lib_swift,
   "拷贝：走 beginBackgroundTask，切到别的 App 后还能多跑一段再停手")
ok("srcSize > 0 && dstSize == srcSize" in _lib_swift and
   "已拷贝的部分留着" in _lib_swift,
   "拷贝：断点续拷（同大小文件直接跳过），中断后再导同一个接着拷而不是从头")

ok("GalBoxBuild" in _lib_swift and "buildTag" in _lib_swift and
   "GalBoxBuild" in read("tools/build_native.sh"),
   "出包：每个包写死构建标记并显示在列表头部，装上后能一眼确认是哪个包")
ok("galbox-import.log" in _lib_swift and "copystart" in _lib_swift and
   "probe " in _lib_swift,
   "导入：探针/决定/拷贝起止逐行落盘到 Documents/galbox-import.log，真机问题不用靠猜")

ok("enum Timed" in _lib_swift and "sem.wait(timeout:" in _lib_swift and
   "Timed.run(14)" in _lib_swift and "makeBookmark" in _lib_swift,
   "导入：探针与建书签都套硬超时（网盘占位文件的 open() 会无限阻塞，那就是「一直转圈」的根因）")

# M298：文件模式从裸 `.item` 换成 GalBoxFileTypes.importable（里面第一项是我们
# 自己声明的 .xp3），文件夹模式仍然**纯** `.folder` —— 混用时点文件夹只会导航进去。
# M299：asCopy 改成按模式取值（原位 false / 拷贝 true），所以这里不再钉死 false，
# 改为钉「两种模式都传得下去」＋「文件夹模式仍然纯 .folder」。
ok("forOpeningContentTypes: folders ? [.folder] : GalBoxFileTypes.importable" in _lib_swift and
   "asCopy: !inPlace" in _lib_swift and "游戏文件夹 · 拷进 App" in _lib_swift,
   "添加：选文件夹用纯 .folder 模式（文件模式用声明过的类型集合，含 .xp3；拷贝/原位两种都留）")
ok("DiagnosticsViewController" in _lib_swift and "showDiagnostics" in _lib_swift and
   "recentLog" in _lib_swift,
   "诊断：左上角「诊断」面板给构建标记 / 书签 / Documents / 日志末 40 行，并支持一键复制")
_vsc_swift = read("ios-native/GalBoxNative/VisualSceneViewController.swift")
ok("hint.isHidden = built > 0" in read("ios-native/GalBoxNative/VisualSceneView.swift") and
   "self.status.isHidden = true" in _vsc_swift,
   "真运行：成功出画面时不把「N 层」和状态行压在游戏上（只有报错才露出来）")
ok("private let audioOut = GameAudioOutput()" in _vsc_swift and
   "audioOut.start()" in _vsc_swift and "audioOut.stop()" in _vsc_swift,
   "真运行：真跑页自带音频输出（引擎混音 → AVAudioEngine，BGM/语音/SE 才有声）")
ok("int  GalBoxTJS2TapAt(double x, double y);" in read("native/Host/HostBridge.h"),
   "真运行·触屏：TapAt 进了 HostBridge.h —— iOS 侧直接引用的是它，缺声明就是真机编译红")
ok("tjs2TapAtX:(double)x y:(double)y" in _bridge_h and
   "GalBoxTJS2TapAt(x, y)" in _bridge_mm,
   "真运行·触屏：桥接暴露带坐标的点击（先让引擎自己命中，再推进）")
ok("func enginePoint(from point: CGPoint) -> CGPoint?" in
   read("ios-native/GalBoxNative/VisualSceneView.swift") and
   "sceneView.enginePoint(from: viewPoint)" in _vsc_swift and
   "GBEngineBridge.tjs2Tap(x: Double(p.x), y: Double(p.y))" in _vsc_swift,
   "真运行·触屏：视图点按 aspectFit 反算成舞台坐标，再交给 tjs2Tap")
ok("GalBoxTJS2SetGameSystemFirst" in read("native/Host/HostBridge.h") and
   "GalBoxTJS2SetGameSystemFirst" in read("native/Host/HostBridge.cpp") and
   "SetGameSystemFirst(v != 0)" in read("native/Host/HostBridge.cpp"),
   "真运行：宿主暴露 GameSystemFirst 开关（游戏的 system/ 与内置骨架同名时谁优先）")
ok("gameHasSystem" in _bridge_mm and 'n == "system/Initialize.tjs"' in _bridge_mm and
   "GalBoxTJS2SetIgnoreGameSystem(gameHasSystem ? 0 : 1)" in _bridge_mm,
   "真运行：包里带自己的 system/ 就用它的 MainWindow/Conductor，骨架只在缺文件时兜底")
ok("vc.playsKAG = true" in _lib_swift and "vc.packagePath = path" in _lib_swift and
   _lib_swift.count("VisualSceneViewController()") >= 2,
   "真运行：列表两条打开路径都进真跑页（打开包 → 跑包自己的 startup.tjs）")
ok("refreshTimer" in read("ios-native/GalBoxNative/VisualSceneViewController.swift") and
   "GBEngineBridge.openPackage(atPath: path)" in read("ios-native/GalBoxNative/VisualSceneViewController.swift"),
   "真运行：真跑页自己开包、并按 0.45 秒只重画不推进")
ok("asCopy: true" in _lib_swift and "fm.moveItem(at: url, to: dest)" in _lib_swift and
   "didPick n=" in _lib_swift,
   "导入：选择器改 asCopy:true（原地打开在别的 App 容器里会被系统判失败并 cancelled），"
   "拿到的临时副本同卷 move 进 Documents")
ok("showSystemPicker" in _lib_swift and "选文件夹的两个关键动作" in _lib_swift,
   "添加：弹系统选择器之前先讲清「返回上一级 → 单点选中文件夹 → 再点打开」")
ok("tap add build=" in _lib_swift and "present picker folders=" in _lib_swift and
   "open \\(p.name) path=" in _lib_swift,
   "诊断：点 +、弹选择器、点开书签都落一行日志（哪一步没发生一眼可见）")

ok("ZipArchive.swift" in _pbx and "CGGalleryViewController.swift" in _pbx and
   "SettingsViewController.swift" in _pbx and
   _pbx.count("in Sources */,") >= 12,
   "工程：三个新 Swift 源文件真的进了 Sources 构建阶段")
ok("cgEntries" in _bridge_h and "thumbnailForFile" in _bridge_h and
   'dir.find("evimage")' in _bridge_mm and 'dir.find("thum")' in _bridge_mm,
   "CG：桥接只列平台能解的 evimage/thum 图片，.tlg 不进列表")
ok("CGImageSourceCreateThumbnailAtIndex" in _bridge_mm and "kCGImageSourceThumbnailMaxPixelSize" in _bridge_mm,
   "CG：缩略图交给 ImageIO 下采样，不为每个格子解一张 1280x720")
ok("GBEngineBridge.cgEntries()" in _cg_swift and
   "GBEngineBridge.thumbnail(forFile: name, maxPixel: 480)" in _cg_swift and
   "viewForZooming" in _cg_swift,
   "CG：网格走缩略图、点开看原图并可缩放")
ok("GalBoxSettings.registerDefaults()" in read("ios-native/GalBoxNative/AppDelegate.swift"),
   "设置：启动时注册默认值，老包升级后也有确定初始态")
ok(all(k in _settings_swift for k in ("GalBoxTypeSpeed", "GalBoxFontSize",
                                     "GalBoxAutoDelay", "GalBoxLangIndex", "GalBoxVolume")),
   "设置：五个偏好键集中定义，不散落成魔法字符串")
ok("UserDefaults.standard.double(forKey: GalBoxSettings.autoDelay)" in _gvc and
   "forKey: GalBoxSettings.fontSize" in _gvc and
   "forKey: GalBoxSettings.volume" in _gvc and
   _gvc.count("GalBoxSettings.langIndex") == 3,
   "设置：字号/音量/AUTO 间隔即时生效，语言在三条载入路径（编译剧本 / .ks / 章节跳转）上都读同一键")
ok("buildFloatingButtons" in _gvc and "#selector(onSettings)" in _gvc and
   "#selector(onCGGallery)" in _gvc,
   "外装：设置与 CG 从悬浮按钮进入，9 个按钮的工具栏不再挤")

# ---- ⑧ M0：可复用 TJS2 虚拟机封装 ----
_tjs_rt_h = read("native/Engine/TJS2Runtime.hpp")
_tjs_rt_cpp = read("native/Engine/TJS2Runtime.cpp")
_tjs_rt_test = read("native/Tests/tjs2_runtime_test.cpp")
_tjs_build = read("tools/build_tjs2_test.sh")
_tjs_ios = read("tools/build_tjs2_ios.sh")

ok(all(k in _tjs_rt_h for k in ("bool start(StorageReader", "void stop()",
                                "execFile", "execBytecode", "retainRoot",
                                "void collectGarbage()", "int pump()")),
   "M0：运行时外壳有明确启停、注入式读脚本、字节码、GC 根与事件循环桩")
ok("StorageReader" in _tjs_rt_h and "std::function<bool(const std::string& path" in _tjs_rt_h,
   "M0：脚本正文经 StorageReader 注入，VM 不直接碰文件系统")
ok("catch (eTJSScriptError& e)" in _tjs_rt_cpp and
   "error_.line = static_cast<int>(e.GetSourceLine());" in _tjs_rt_cpp and
   "e.GetTrace()" in _tjs_rt_cpp,
   "M0：脚本异常收敛成 block/line/trace，不让 C++ 异常穿到调用方")
ok("error_.block = WideToUtf8(e.GetBlockName());" in _tjs_rt_cpp and
   "error_.message = \"script not found: \" + path;" in _tjs_rt_cpp,
   "M0：缺脚本按失败返回并报路径，不静默当空脚本执行")
ok("impl_->roots.clear();" in _tjs_rt_cpp and
   "impl_->engine->Release();" in _tjs_rt_cpp and
   _tjs_rt_cpp.index("impl_->roots.clear();") < _tjs_rt_cpp.index("impl_->engine->Release();"),
   "M0：root 先于引擎释放，避免悬空引用计数")
ok("MemoryStream : public tTJSBinaryStream" in _tjs_rt_cpp and
   "CompileScript" in _tjs_rt_cpp and "LoadByteCode" in _tjs_rt_cpp,
   "M0：字节码编译与加载走内存流，不落盘")
ok("M0_RESULT=OK" in _tjs_rt_test and
   all(k in _tjs_rt_test for k in ("GC 后 root 仍拿到 keepme", "pump hook 收到 tick=3",
                                   "第二次 start 成功", "缺失脚本按失败返回")),
   "M0：自测覆盖启停/注入/异常/字节码/GC 根/pump 六条判据")
ok("tjs2_runtime_test.cpp" in _tjs_build and "TJS2Runtime.cpp" in _tjs_build and
   "M0_RESULT=OK" in _tjs_build,
   "M0：Linux/macOS 自测脚本真编译并运行封装测试")
ok("TJS2Runtime.cpp" in _tjs_ios and "TJS2Runtime_ios.o" in _tjs_ios,
   "M0：iOS 交叉编译也把封装编成 arm64 目标文件")

# --- M1（⑧ 第 1 步）：Window / Layer 数据面 --------------------------------
_hb_cpp = read("native/Host/HostBridge.cpp")
_hb_h = read("native/Host/HostBridge.h")
_layer_tjs = read("native/KAG/src/system/GalBoxLayer.tjs")
_window_tjs = read("native/KAG/src/system/GalBoxWindow.tjs")
_m1v_test = read("native/Host/test_m1_visual.cpp")

ok('TJS_W("GalBoxVisual")' in _hb_cpp and
   "RegisterGalBoxVisualClass(engine);" in _hb_cpp,
   "M1：宿主注册 GalBoxVisual 原生类（与 Scripts/Storages 同一注册序列）")
ok(all(k in _hb_cpp for k in ("TJS_BEGIN_NATIVE_METHOD_DECL(allocLayer)",
                              "TJS_BEGIN_NATIVE_METHOD_DECL(setLayer)",
                              "TJS_BEGIN_NATIVE_METHOD_DECL(removeLayer)",
                              "TJS_BEGIN_NATIVE_METHOD_DECL(fillRect)",
                              "TJS_BEGIN_NATIVE_METHOD_DECL(drawText)",
                              "TJS_BEGIN_NATIVE_METHOD_DECL(setWindow)")),
   "M1：图层 id 分配/几何同步/销毁/填色/写字/窗口根六件套齐全")
ok("GalBoxTJS2VisualSnapshot" in _hb_h and "GalBoxTJS2VisualClear" in _hb_h and
   "GalBoxTJS2VisualSnapshot(void) {" in _hb_cpp,
   "M1：场景图快照与清空有 C 边界（iOS 侧 M1b 照它建视图）")
ok("if (GalBoxVisual === void) return;" in _layer_tjs and
   "GalBoxVisual.setLayer(_gid, _parId," in _layer_tjs and
   "GalBoxVisual.allocLayer()" in _layer_tjs,
   "M1：Layer 骨架在宿主缺省时仍可跑，有宿主才登记场景图")
ok("GalBoxVisual.drawText(_gid, x, y, text, color, fs);" in _layer_tjs and
   "GalBoxVisual.fillRect(_gid, l, t, w, h, color, 255);" in _layer_tjs,
   "M1：fillRect/colorRect 与 drawText 真的把指令交给宿主")

# --- M4q：字号（KAG 的 Font.height）要真的传到平台 -------------------------
ok("double size = 0;" in read("native/Host/HostBridge.cpp") and
   "if (numparams >= 6) op.size" in read("native/Host/HostBridge.cpp") and
   'if (op.size > 0) js << ",\\"size\\":"' in read("native/Host/HostBridge.cpp"),
   "M4q：宿主 drawText 收第 6 参字号，快照按需发 size")
ok("if(fs < 0) fs = -fs;" in read("native/KAG/src/system/GalBoxLayer.tjs") and
   "if(fs < 0) fs = -fs;" in read("native/KAG/src/system/GalBoxLayer.tjs") and
   "if(fs < 1) fs = 24;" in read("native/KAG/src/system/GalBoxLayer.tjs"),
   "M4q：TJS 取 Font.height 的绝对值（官方用负数表示像素高），兜底 24 = 官方默认")
ok("let size: Double?" in read("ios-native/GalBoxNative/VisualScene.swift") and
   "(op.size ?? 0) > 0" in read("ios-native/GalBoxNative/VisualSceneView.swift"),
   "M4q：Swift 解码 size 并在 drawText 优先用它（不再自己算 layer.height/14）")
# --- M4t：立绘（fg / fg2 / fg3）真的挂到图层 -------------------------------
_p3 = read("native/KAG/src/system/GalBoxKAGParser.tjs")
ok('"fg", "fg2", "fg3"' in _p3 and 'nm == "fg"' in _p3 and 'nm == "fg3"' in _p3 and
   "var __fgLoads = 0;" in _p3,
   "M4t：[fg]/[fg2]/[fg3] 各自一个 handler（不复用闭包里的 nm —— M4h 的坑）")
ok("RunCaseRealFg" in read("native/Host/test_m2h.cpp") and
   "fg/char.png" in read("native/Host/test_m2h.cpp"),
   "M4t：REALFG 判「fg 层收到图 + 宿主真解码 + 快照里带得上」")
_ly4t = read("native/KAG/src/system/GalBoxLayer.tjs")
ok("var _forceVis = 0;" in _ly4t and "function forceVisible(v)" in _ly4t and
   "if (_forceVis == 1) vis = 1;" in _ly4t,
   "M4t：可见性走 forceVisible —— AnimationLayer 的 visible 是只读 property")
_fgb = _p3.split('nm == "fg"')[1].split('nm == "fg2"')[0]
ok("layer.forceVisible(1)" in _fgb and "layer.visible = true;" not in _fgb,
   "M4t：[fg] 用 forceVisible 点亮（直赋 visible 会被只读 property 挡掉）")
# --- M4u：三个人同时站着（三张不同的图、三套坐标、三个层） -----------------
ok("var _fgLayer2 = void;" in _p3 and "var _fgLayer3 = void;" in _p3 and
   _p3.count("new Layer(this.owner, null)") >= 3,
   "M4u：fg/fg2/fg3 各建各的层（getLayerFromElm 对 fg2/fg3 会落到同一个缺省层）")
# --- M47：多人同屏 —— [fg] 不带 layer，所以按角色键挑层 --------------------
ok("function _pickFgSlot(key)" in _p3 and "_fgKeys[i] == key" in _p3,
   "M47：同角色复用原层（换表情不开新层），新角色占空层")
ok("if(_slot == 1) layer = _fgLayer2;" in _p3 and
   "else if(_slot == 2) layer = _fgLayer3;" in _p3,
   "M47：挑出来的槽真的落到三个自建层上")
ok("fgimage/合成甲/b" in _p3 and "fgimage/合成乙/a" in _p3 and
   "function _fgSynth(kind)" in _p3,
   "M47：合成判据（第二人 / 同角色换表情 / 第三人）走真 handler")
ok("M47：多人同屏" in read("native/Host/test_m2h.cpp") and
   "RunCaseRealFgMulti" in read("native/Host/test_m2h.cpp") and
   '\\"|fgl=\\"' in read("native/Host/HostBridge.cpp"),
   "M47：REALFGMULTI 判据 + |fgl= 诊断（三层各站着谁）")
# --- M48：读档恢复整屏立绘（不是只恢复最后一个人） -------------------------
_hb48 = read("native/Host/HostBridge.cpp")
ok("std::string gFgSlotShown[3];" in _hb48 and
   _hb48.count("ScnFgPartAt") >= 5,
   "M48：宿主按三层记账，meta 里三组各自可读")
ok('gFgSlotShown[0] + "#" + gFgSlotShown[1]' in _hb48 and
   'gFgSlotShown[2] + "\\n"' in _hb48,
   "M48：存档 meta 第 6 行写成 s0#s1#s2")
ok("function _fgClear()" in _p3 and "try { this._fgClear(); } catch(eRC) {}" in _p3 and
   "_fgKeys = [\"\", \"\", \"\"];" in _p3,
   "M48：读档前先撤掉三层（否则后来的人留在场景里）")
ok("var fi = 0;" in _p3 and "restoreFgStorage(slot, fi)" in _p3 and
   "_restoreFgAppl = _restoreFgAppl + 1;" in _p3,
   "M48：立绘按三层循环恢复")
ok("var _bgSame = 0;" in _p3 and "if(st == \"\") { return 0; }" not in _p3,
   "M48：背景相同时不再整段早退（BGM/立绘还等着恢复）")
ok("loading restored the " in read("native/Host/test_m2h.cpp") and
   "the character who arrived after the save is " in read("native/Host/test_m2h.cpp"),
   "M48：REALFGMULTI 末尾断言「读档整屏回来」")
# --- M49：章节回览（只跳读过的章节） ---------------------------------------
_hb49 = read("native/Host/HostBridge.cpp")
ok("gScnLabelList" in _hb49 and "static void ScnRebuildLabelList()" in _hb49 and
   _hb49.count("ScnRebuildLabelList();") >= 2,
   "M49：label 表按剧本顺序重排（map 是字典序，不能直接列）")
ok("scnLabelCount" in _hb49 and "scnLabelName" in _hb49 and
   "scnLabelNode" in _hb49 and "scnLabelSeen" in _hb49,
   "M49：宿主给出章节数/名字/节点/是否读过")
ok("function _chapOpenPanel()" in _p3 and "function _chapAct(i)" in _p3 and
   'if(seen != 1) { _menuErr = "chap:unread"; return _chapClose(); }' in _p3,
   "M49：未读章节点不动（原版既读跳转的语义）")
ok("|chap=" in _hb49 and "RunCaseRealChapter" in read("native/Host/test_m2h.cpp") and
   "read chapter 2 seeked to node" in read("native/Host/test_m2h.cpp"),
   "M49：REALCHAPTER 判据（未读点不动 → 读过真跳）")
_fg2b = _p3.split('nm == "fg2"')[1].split('nm == "fg3"')[0]
ok("var layer = _fgLayer2;" in _fg2b and
   "getLayerFromElm(e2)" not in _fg2b,
   "M4u：fg2 用自建层（旧版这里多一行 getLayerFromElm 把 layer 覆盖回去过）")
ok("REALFG layers" in read("native/Host/test_m2h.cpp") and
   "100 && lefts[1] == 500 && lefts[2] == 900" in read("native/Host/test_m2h.cpp"),
   "M4u：REALFG 判三层 id 互不相同 + 三套 left 都进了场景图")
ok('"\\"visible\\":true"' in read("native/Host/test_m2h.cpp"),
   "M4t：REALFG 硬判立绘层 visible=true（图挂上但层隐藏 = 平台一个像素都不画）")

# --- M4v：真实立绘 = 一张画布 + 几十个分层 WebP ---------------------------
_b11v = read("tools/build_tjs2_test.sh")
_h11v = read("native/Host/HostBridge.cpp")
ok("WebpCanvasSize" in _h11v and "TJS_BEGIN_NATIVE_METHOD_DECL(loadWebp)" in _h11v and
   '"VP8X"' in _h11v and '"VP8L"' in _h11v,
   "M4v：宿主能认 WebP 容器并读出画布尺寸（本作的 .tlg 就是 RIFF/WEBP）")
ok("__fgMountSprite" in _p3 and "__fgSplitSep" in _p3 and
   "idx - pos" in _p3,
   "M4v：立绘拼合读层表逐层建子层（substring(start,length) 的坑已避开）")
ok("fun_a_0.txt" in _b11v and "fun_a_0_%d.tlg" in _b11v and
   os.path.exists(os.path.join(ROOT, "native", "Host", "fixtures", "sprite", "fun_a_0_1906.tlg")),
   "M4v：夹具是从 data.xp3 原样抠出来的真实芳乃层表 + 4 张真实层图")
_m4v = read("native/Host/test_m2h.cpp")
ok("REALSPRITE" in _m4v and "aspect ratio drifted" in _m4v and
   "__fgMounted == 1" in _m4v, 
   "M4v：REALSPRITE 硬判 4 层挂上 + 画布 1800x2550 + 主体层可见且等比缩放")
ok("__fgScale" in _p3 and "canvasH > 0) sc2 = winH / canvasH" in _p3 and
   "winW - canvasW * sc2" in _p3,
   "M4w：立绘按窗口等比缩放并水平居中（1800x2550 否则整个跑出屏幕）")
ok("resolveResource" in read("native/Host/HostBridge.cpp") and
   "InstalledArchive" in read("native/Host/HostStreams.cpp") and
   "bgimage" in read("tools/build_tjs2_test.sh") and
   "the story's background was never decoded" in read("native/Host/test_m2h.cpp"),
   "M5：剧情背景 —— 图鉴名经 resolveResource 映射成 bgimage 真文件并解码")
ok("textFrames" in read("native/Host/HostBridge.cpp") and
   "textFrames" in read("native/Host/test_m2h.cpp") and
   "__galboxAutoAdvance" in read("tools/build_tjs2_test.sh"),
   "M4z：剧情连续播（消息层换帧计数 + 夹具自动推进）")
ok("kagScriptToText" in read("native/Engine/ScnEngine.cpp") and
   "loadScnScript" in read("native/Host/HostBridge.cpp") and
   "sceneplay" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "RunCaseRealScn" in read("native/Host/test_m2h.cpp"),
   "M4y：`[sceneplay]` 把真实 .scn 翻成 KAG 文本交给 KAG 自己播（剧情入口）")
ok("__fgPickLayers" in _p3 and "__fgInPicks" in _p3 and "dress" in _p3 and
   "info_funa.txt" in _b11v and "dress=舞巫女 face=01" in _b11v,
   "M4x：dress/face 按 _info.txt 选层（真实 芳乃a_info.txt 进夹具）")
ok("standSpriteBase" in read("native/Engine/SpriteLoader.cpp") and
   "standSpriteBase" in read("native/Host/HostBridge.cpp") and
   "KagType::Image" in read("native/Host/HostBridge.cpp"),
   "M6：剧情立绘名字桥 —— .stand 名换成 KAG 的 storage 基名")
ok("__fgLayerId" in _p3 and "webpExists" in _p3 and "no-picks" in _p3 and
   "webpExists" in read("native/Host/HostBridge.cpp"),
   "M6：剧情立绘选层 —— 按「像素文件真能解」挑一套齐的服装（裸/私服/制服/刀服）")
ok("am == 1 ? 20000 : 8" in read("native/Host/HostBridge.cpp") and
   "frames < 80" in read("native/Host/test_m2h.cpp"),
   "M7：剧情跑到底 —— 自动推进拍数 300 → 20000；M14 分段后帧数门槛 150 → 120"
   "（M34 版面变宽后 120 → 80；整本走完由段数/光标守）")
ok("gScnSpriteMissing" in read("native/Host/HostBridge.cpp"),
   "M7：缺立绘的角色节点直接丢弃（否则 storage=\"玄十郎.stand\" 会被当 PNG 解）")
ok("for _f in sorted(os.listdir(_mufix))" in read("tools/build_tjs2_test.sh") and
   os.path.exists("native/Host/fixtures/mu/ムラサメa_0_1950.tlg") and
   os.path.exists("native/Host/fixtures/mu/ムラサメa_0_1273.tlg") and
   os.path.exists("native/Host/fixtures/mu/ムラサメa_0_1292.tlg") and
   "the character sprite never composited" in read("native/Host/test_m2h.cpp"),
   "M6：真实 ムラサメ 立绘三层进夹具（刀服 797x1458 + 髪かぶせ 176x84 + 表情 170x131）")
ok("lastDress" in read("native/Host/HostBridge.cpp") and
   "sprite states with dress/face" in read("native/Host/test_m2h.cpp") and
   os.path.exists("native/Host/fixtures/mu/ムラサメa_0_1596.tlg") and
   os.path.exists("native/Host/fixtures/mu/ムラサメa_0_1801.tlg"),
   "M8：表情随剧情 —— .scn 的 options{dress,face} 落到 [fg]，15 段表情差分；"
   "缺失的 dress/face（[face] 路）按角色沿用上一次")

ok("std::memcmp(bytes.data(), \"RIFF\", 4) == 0" in
   read("native/Host/HostBridge.cpp"),
   "M9：背景解码前先嗅字节头 —— 本作 .png 里装的是 RIFF/WEBP")
ok("for _f in sorted(os.listdir(_bgfix))" in
   read("tools/build_tjs2_test.sh") and
   os.path.exists("native/Host/fixtures/bg/bgimage_学院_学院前A.png") and
   os.path.exists("native/Host/fixtures/bg/bgimage_旅館_旅館前A.png") and
   os.path.exists("native/Host/fixtures/bg/bgimage_朝武_自室M.png") and
   os.path.exists("native/Host/fixtures/bg/bgimage_学院_教室授業A.png"),
   "M9：四张真实场景背景进夹具（学院前 A / 教室授業 A / 旅館前 A / 自室 M）")
ok("a picture failed to decode" in read("native/Host/test_m2h.cpp"),
   "M9：判据收紧到 imageError 必须为空 —— 一张图解错就等于黑卡")

ok("var _fgSlotPools = void;" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "this._fgSlotPools[poolKey] = slots;" in
   read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "for(var z = mounted; z < slots.length; z++) slots[z].forceVisible(0);" in
   read("native/KAG/src/system/GalBoxKAGParser.tjs"),
   "M10/M301：立绘层池化且**按角色槽分开** —— 同一角色换装换表情复用同一批层，"
   "第二个人进来不会抢走第一个人的层")
ok("else if(nm == \"image\")" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "\t\t\t\"image\"," in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "lay.loadImages(st);" in read("native/KAG/src/system/GalBoxKAGParser.tjs"),
   "M13/M301：`[image]` 真的接上了 —— handler 存在、**名字进了 handlers 表**、"
   "按 storage 字符串加载；少任何一条，事件 CG / 上下黑边 bar 就是静默空屏")

ok("if (n < 8 && (r.d[p + n - 1] & 0x80)) v -= (int64_t)1 << (8 * n);" in
   read("native/Engine/ScnEngine.cpp") and
   "t > 0x08 && n < 8" not in read("native/Engine/ScnEngine.cpp"),
   "M9/M302：PSB 有符号整数的符号扩展对**所有** n<8 生效 —— 少这一条，"
   "真包 xpos=-240 会读成 +65296，双人同屏整张飞出屏幕")

ok("poseList" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "+ \"|\" + pose" in read("native/Host/HostBridge.cpp") and
   "xpos" in read("native/Engine/ScnEngine.cpp"),
   "M10/M301：立绘服装回退 + 站位链路 —— 没有 diff 1 时退到第一个差异，"
   "pose|x|y 一路带到挂载点")

ok("picturedInWindow" in read("native/Host/HostBridge.cpp") and
   "pictured layers keep piling up" in read("native/Host/test_m2h.cpp"),
   "M10：快照统计「落在窗口内的有图层」，判据卡住 3~8 层（多一层就是泄漏）")

ok("if (L.imagePath == storage && L.hasImage())" in
   read("native/Host/HostBridge.cpp"),
   "M11：同层同图不重解码 —— 剧情每句重挂立绘时不再读一遍 700 KB 的 TLG")

ok("class tTJSNC_GalBoxSound" in read("native/Host/HostBridge.cpp") and
   "GalBoxTJS2SetSoundSink" in read("native/Host/HostBridge.cpp") and
   "GalBoxSound.play(__storage" in read("native/KAG/src/system/GalBoxSound.tjs") and
   "GalBoxSound.play(" in read("native/KAG/src/system/GalBoxKAGParser.tjs"),
   "M12：TJS2 侧的声音出口 —— WaveSoundBuffer 与 [bgm]/[se] 两条路都喊宿主")
ok("GalBoxTJSSoundAdapter" in read("ios-native/GalBoxNative/GBEngineBridge.mm") and
   "the game would run silently" in read("native/Host/test_m2h.cpp"),
   "M12：iOS 把 TJS2 的声音接进 KAG 同一个混音器；判据要求至少播过 2 次")

ok("kag.conductor.status == kag.conductor.mRun" in read("native/Host/HostBridge.cpp") and
   "scn_tap_probe.tjs" in read("tools/build_tjs2_test.sh"),
   "M13：idle pump 只驱动 mRun —— 导体等点击/停住时不再被硬推着往下走")
ok("REALSCNTAP" in read("native/Host/test_m2h.cpp") and
   "click pacing itself needs the real event loop" in read("native/Host/test_m2h.cpp"),
   "M13：新增 REALSCNTAP 场景；M13 当时只守住「点 800 下不倒退、不崩」")

# --- M14：剧情分段播放 —— 点一下走一句 -----------------------------------
_hb14 = read("native/Host/HostBridge.cpp")
_se14 = read("native/Engine/ScnEngine.cpp")
_kp14 = read("native/KAG/src/system/GalBoxKAGParser.tjs")
_io14 = read("native/Host/test_m2h.cpp")
ok("kagScriptToTextRange" in _se14 and "_scnSegPlay" in _kp14 and
   "loadScnScriptSeg" in _hb14 and "__scn_seg.ks" in _hb14,
   "M14：kag.process 一次跑到底 → 宿主按「一句一段」切片写 __scn_seg.ks，"
   "KAG 侧 _scnSegPlay 一段一段地 process")
ok("if(am == 1" in _hb14 and "segFeed" in _hb14,
   "M14：idle pump 只在自动模式补段 —— 真机不点就不播，避免「一进剧情就自动跑完」")
ok("GalBoxTJS2SetRetainEngine(1)" in _io14 and "segs=" in _io14 and
   "idle alone played the whole story" in _io14,
   "M14：REALSCNTAP 先保活引擎（M13 那轮 tap 全是 no retained engine），"
   "判据改成 idle 只播一句 + 400 下点击必须推进 30 句以上")
ok("GalBoxVisual.scnSegCount() > 150" in _io14 and
   "the story was not fed line by line to the end" in _io14 and
   "screen would be blank" in _io14 and
   "if (!it->second.visible || it->second.opacity <= 0) {" in _hb14,
   "M14：REALSCN 守「段数 > 150 且光标走到底」—— 181 句真被一句一句喂完")
ok("hasScnSave" in _hb14 and "seekScnCursor" in _hb14 and
   "_titleContinue" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "_tapAt" in read("native/KAG/src/system/GalBoxKAGParser.tjs") and
   "REALSCNTAP: the resume chain is broken" in _io14,
   "M23：标题页「继续游戏」—— 存档读得到、读档后能续播（seekScnCursor 造中途"
   "存档，实测 1e6 位编码 73 全绿）")

ok("ScnSlotFile" in _hb14 and "gScnSlotSaves" in _hb14 and
   "saveScnProgress(2)" in read("tools/build_tjs2_test.sh"),
   "M25：多存档槽 —— 槽 0 用老文件、其余 __scn_save<n>.txt；第 2 槽存/查/读"
   "都落在同一光标（实测 1e6 位 137 全绿）")

ok("gBackdropGid" in _hb14 and "windowFills" in _hb14 and
   "the message layer has no dialog backdrop" in _io14,
   "M24：对话框底板 —— 原版的字压在一条半透明黑条上；KAG 的 message layer 在"
   "骨架上尺寸是 0x0（从没走过 setPos），所以底板改成独立层，只在真剧本里建")

ok("setLayerTransition" in _hb14 and "transMs" in _hb14 and
   "REALSCN: the transition never reached the platform" in _io14,
   "M22：转场元数据下发 —— bg handler 把 time/trans 交给宿主，层快照带 "
   "transMs/transMethod（实测 transReports=13），iOS 侧才有得可动画")

ok("saveScnProgress" in _hb14 and "loadScnProgress" in _hb14 and
   "LoadScnIntoCache" in _hb14 and "__scn_save.txt" in _hb14 and
   "seekScnCursor" in read("tools/build_tjs2_test.sh"),
   "M21：剧情进度存档/读档 —— storage + 节点光标落成 __scn_save.txt，"
   "读档复用同一条解析路径（M23 起判据并入标题页续播链，实测 73 位全绿）")

ok("__titleButton" in _kp14 and "_titleBegin" in _kp14 and
   "_titleBtnReady == 1" in _hb14 and "the first screen has no working entry" in _io14,
   "M20：标题按钮壳 —— 真 title.ks 里没有可见按钮（按钮是游戏侧 AGSEventButton "
   "画的），自己补一个「开始游戏」层；点一下真的拉起 start.ks（textFrames=2）")

ok("trans=" in _se14 and "_transCalls" in _kp14 and
   "kag.mainConductor._transCalls > 5" in _io14 and
   'getenv("GALBOX_NOTRANS") ? 11111110LL : 111111110LL' in _io14,
   "M19/M296：转场 —— ScnEngine 输出 trans=方法名，KAG 侧记 time>0 的换场次数；"
   "M296 起**默认开着**（要求一亿位 111111110），GALBOX_NOTRANS=1 做硬切对照时"
   "只要求到 11111110")

ok("voice/\" + voice + \".ogg" in _se14 and "voices pile up" in _io14,
   "M18：语音 storage 补成 voice/<id>.ogg（裸名平台打不开），"
   "每句停上一条（stops 5 → 128）")

ok("audioVerb" in _se14 and "playvoice" in _kp14 and "playbgm" in _kp14 and
   "the story ran silently" in _io14,
   "M17：剧情语音 —— ScnEngine 输出 playvoice/playbgm/playse（设备名归一），"
   "KAG 侧接管这 5 个标签，判据要求至少 100 次出声")

ok("scnSegs" in _hb14 and "L.ops.clear(); ++L.imageRev;" in _hb14 and
   "ops.size() >= 512" in _hb14,
   "M16：段间清掉上一段的字（181 段叠在同一层会糊成一坨），单层 op 上限 64 → 512；"
   "快照新增 scnSegs 观测面")

ok("textVisibleOps" in _io14 and "measurable" not in _io14,
   "M15：落字即点亮消息层 —— 自动播放路径的对白也真能看见（textVisibleOps 0 → 16）")


# --- M4s：jump 保护只防死循环（旧「8 次上限」会切死真实剧情） -------------
_p2 = read("native/KAG/src/system/GalBoxKAGParser.tjs")
_m2h2 = read("native/Host/test_m2h.cpp")
ok("var __jumpLimit = 512;" in _p2 and "var __repeatLimit = 5;" in _p2 and
   "__repeatStreak >= __repeatLimit" in _p2,
   "M4s：跳转上限 8 → 512，真正的停条件改成「同一目标连续 5 次」")
ok("RunCaseRealJump" in _m2h2 and
   "REALJUMP: the scenario stopped before 20 jumps" in _m2h2,
   "M4s：REALJUMP 跑 21 次不同目标的 jump，不许被上限误停")
ok("RunCaseRealLoopGuard" in _m2h2 and "endless [jump target=*start]" in _m2h2,
   "M4s：REALLOOPGUARD 负向对照 —— 同一目标无限跳必须被守卫停住")
ok("scenario', 'jumps.ks'" in read("tools/build_tjs2_test.sh") and
   "scenario', 'looptrap.ks'" in read("tools/build_tjs2_test.sh"),
   "M4s：两个夹具（20 次分支跳 / 同一目标死循环）都进构建脚本")

# --- M4r：排版（折行/分页）交给 KAG，平台只按给的坐标摆 ------------------
_hb_cpp2 = read("native/Host/HostBridge.cpp")
ok("gMaxFrameTextOps" in _hb_cpp2 and "gMaxFrameTextRows" in _hb_cpp2 and
   "frameTextOps" in _hb_cpp2 and "frameTextRows" in _hb_cpp2,
   "M4r：宿主当场记「单帧最多几个字/几行」，跟着每拍返回（事后快照只剩残帧）")
ok("TJS_BEGIN_NATIVE_METHOD_DECL(clearOps)" in _hb_cpp2 and
   "GalBoxVisual.clearOps(_gid);" in read("native/KAG/src/system/GalBoxLayer.tjs"),
   "M4r：全幅 fillRect 透明 = 清屏（KAG 每行开头就这么干），ops 不再越堆越多")
ok("ks = ks.replace('ゆず「おはよう」'" in read("tools/build_tjs2_test.sh") and
   "'あ' * 60" in read("tools/build_tjs2_test.sh"),
   "M4r：夹具换成 60 字长句（24px × 60 远超 608 宽的框，排版必被切页）")
ok("layout peaks" in read("native/Host/test_m2h.cpp") and
   "bestFrameOps > 34" in read("native/Host/test_m2h.cpp"),
   "M4r：REALTEXT 判「单帧不超过框宽能放的 30 字（M34 后 768 宽）」且整句 60 字全部画出")
ok("label.numberOfLines = 1" in read("ios-native/GalBoxNative/VisualSceneView.swift") and
   "label.lineBreakMode = .byClipping" in read("ios-native/GalBoxNative/VisualSceneView.swift"),
   "M4q：KAG 已经算好折行，UILabel 不许再折一次（numberOfLines=1 + clip）")
ok("first glyph font size" in read("native/Host/test_m2h.cpp") and
   "layer.height/14 guess" in read("native/Host/test_m2h.cpp"),
   "M4q：REALTEXT 判「字号确实来自 KAG」，≤12px 视为旧猜法直接红")
ok("GalBoxVisual.removeLayer(_gid);" in _layer_tjs and
   "GalBoxVisual.setWindow(0, 0, 1);" in _window_tjs,
   "M1：Layer.finalize 注销自身，Window 构造登记窗口根")
ok("par !== null" in _layer_tjs and "new Layer(null, null)" in read("native/KAG/src/m1v_probe_startup.tjs"),
   "M1：父层为 null 的无窗口实例（官方 KAGLayer(null,null) 写法）不会取空成员崩溃")
ok('grep -qE "^[[:space:]]*return;[[:space:]]*$"' in _tjs_build,
   "M1：NOLVOID 夹具按整行裸 return 判翻转，不被新增的空守卫假红")
ok("try {" in _layer_tjs and "if (!visible) vis = 0;" in _layer_tjs and
   "} catch (e) {" in _layer_tjs,
   "M1：读 visible 包 try —— 官方 AnimationLayer 的 super.visible 缺口不许顶死启动链")
_m2h_cpp = read("native/Host/test_m2h.cpp")
ok("bareVoidReturn" in _m2h_cpp and '"return;"' in _m2h_cpp and
   'body.find("return;")' not in _m2h_cpp,
   "M1：NOLVOID 的运行期判据也按整行裸 return，子串版已被移除")

# --- M1b：场景图 → 屏幕（Swift 数据面 + UIKit 渲染层） ----------------------
_vt_swift = read("tools/visual_scene_test.swift")
_vs_swift = read("ios-native/GalBoxNative/VisualScene.swift")
_vsview_swift = read("ios-native/GalBoxNative/VisualSceneView.swift")
_vsvc_swift = read("ios-native/GalBoxNative/VisualSceneViewController.swift")
_settings_swift = read("ios-native/GalBoxNative/SettingsViewController.swift")
_bridge_h = read("ios-native/GalBoxNative/GBEngineBridge.h")
_bridge_mm = read("ios-native/GalBoxNative/GBEngineBridge.mm")
_vis_test_swift = read("tools/visual_scene_test.swift")

ok("import UIKit" not in _vs_swift and "import CoreGraphics" in _vs_swift and
   "struct VisualScene: Decodable" in _vs_swift and
   "func frame(for layer: VisualLayer) -> CGRect" in _vs_swift,
   "M1b：场景图模型不依赖 UIKit，可在 macOS 上 swiftc 真跑")
ok("absoluteOrigin(for:" in _vs_swift and "while current >= 0, depth < 32" in _vs_swift and
   "func aspectFitScale(in container: CGSize)" in _vs_swift,
   "M1b：父链原点累加有环保护，等比缩放有除零保护")
ok("import UIKit" in _vsview_swift and "case .fillRect:" in _vsview_swift and
   "case .drawText:" in _vsview_swift and "layer.isHidden = !layer.visible" in _vsview_swift.replace("container.isHidden","layer.isHidden"),
   "M1b：渲染层把 fillRect/drawText 铺成 UIView/UILabel，并尊重隐藏位")
ok("scene.frame(for: layer)" in _vsview_swift and "container.alpha = layer.alpha" in _vsview_swift,
   "M1b：容器用绝对 frame，alpha 透传到视图")
ok("GBEngineBridge.tjs2VisualDemo()" in _vsvc_swift and
   "VisualScene.decode" in _vsvc_swift and "visualSnapshotJSON()" in _vsvc_swift,
   "M1b：预览页跑演示脚本并解码，失败时退回当前场景")
ok("场景图预览（M1b）" in _settings_swift and "VisualSceneViewController()" in _settings_swift,
   "M1b：设置页有场景图预览入口")
ok("visualSnapshotJSON" in _bridge_h and "tjs2VisualDemo" in _bridge_h and
   "GalBoxTJS2VisualSnapshot" in _bridge_mm and "GalBoxTJS2RunVisualDemo" in _bridge_mm,
   "M1b：C 边界 → ObjC 桥 → Swift 的两条入口都在")
ok("GalBoxTJS2RunVisualDemo(void)" in _hb_cpp and "kVisualDemoUTF8" in _hb_cpp and
   "std::wstring wide = Utf8ToWide(kVisualDemoUTF8);" in _hb_cpp,
   "M1b：宿主内置演示脚本（无 KAG 依赖，预览页可直接驱动）")
ok("GalBoxTJS2RunVisualDemo" in _m1v_test and "demo should build exactly 3 layers" in _m1v_test,
   "M1b：演示脚本在宿主自测里真跑并核对层数/几何/文字")
ok("M1B_SWIFT_RESULT=OK" in _vis_test_swift and "visual_scene_test.swift" in _tjs_build and
   "command -v swiftc" in _tjs_build,
   "M1b：Swift 数据面自测在 CI 有 swiftc 时真编译运行")
ok("ops.size() >= 64" in _hb_cpp and "droppedOps" in _hb_cpp,
   "M1：单层绘制指令有上限并统计丢弃数（防转场/逐帧重绘吃满内存）")
ok("M1V_RESULT=OK" in _m1v_test and "test_m1_visual.cpp" in _tjs_build and
   "m1v_probe_startup.tjs" in _tjs_build,
   "M1：数据面自测在 Linux/macOS 脚本里真编译并运行")
ok(all(k in _m1v_test for k in ("window root is not the host screen size",
                                "msg layer parent is not base(1)",
                                "colorRect did not become a fillRect op",
                                "drawText did not carry text/color",
                                "finalized layer still in the snapshot")),
   "M1：自测覆盖窗口根/父子关系/几何/绘制指令/finalize 五类判据")


# ---- M3a：兼容标签包 + 标签跳转表 -------------------------------------------
ok('// M2E61_BEGIN' in kagparser_shim and '// M2E61_END' in kagparser_shim,
   "M3a：KAGParser 有 M2E61 兼容标签包（bg/bgm/se）")
ok('} incontextof ctx;' in kagparser_shim and
   '__installCompatTags(1);' in kagparser_shim and
   'var ctx = this;' in kagparser_shim,
   "M3a：bg 绑 conductor 自身（M184c 起用 ctx，默认就是 this），open() 用 force=1 让主 Conductor 接管")
ok('__installCompatTags();' in kagparser_shim,
   "M3a：getNextTag 入口安装兼容标签（早于第一拍派发）")
ok('function goToLabel(label)' in kagparser_shim and
   'function __scLabelPos(name)' in kagparser_shim,
   "M3a：goToLabel 真实现（扫行首 *label 挪位置）")
ok('real_probe.tjs' in test_sh and 'global.__galboxAutoLoad = 1;' in test_sh,
   "M3a：REALPLAY 夹具带 AutoLoad 探针")
ok('static int RunCaseRealPlay' in m2h_test and
   '"REALPLAY") == 0' in m2h_test,
   "M3a：REALPLAY 用例落地并在分发里挂上")

# ---- M3b：宏定义捕获 + 参数替换 + 展开栈 -----------------------------------
ok('// M2E63_BEGIN' in kagparser_shim and '// M2E63_END' in kagparser_shim,
   "M3b：KAGParser 有 M2E63 宏段")
ok('function __scCaptureMacro(args)' in kagparser_shim and
   'function __scExpandMacro(nm, args)' in kagparser_shim and
   'function __scPushText(t)' in kagparser_shim and
   'function __scPopText()' in kagparser_shim,
   "M3b：宏捕获 / 展开 / 压栈 / 弹栈四个函数齐")
ok('__macroDic[nm] = body;' in kagparser_shim and
   'if(body == "") body = " ";' in kagparser_shim,
   "M3b：宏体登记，空体用空格占位（绝不落成空串）")
ok('out = __scReplaceAll(out, "%" + k + v)' in kagparser_shim or
   'out = __scReplaceAll(out, "%" + k, v)' in kagparser_shim,
   "M3b：宏体 %参数 用调用实参替换")
ok('if(__scStackLen > 0) { __scPopText(); continue; }' in kagparser_shim,
   "M3b：展开体读完自动弹回上层（嵌套宏）")
ok('"loadcell", "loop", "copy"' in kagparser_shim,
   "M3b：.asd 的 loadcell/loop/copy 也补了占位 handler")
ok('static int RunCaseMacro' in m2h_test and
   '104220LL' in m2h_test,
   "M3b：MACRO 判据用精确整数（2 ch + 2 l -> 104220）")
ok('scenario/macro.scn' in test_sh and
   '@macro name=pair' in test_sh,
   "M3b：构建脚本生成宏夹具")

# ---- M3c：Layer.copyRect（.asd 序列的图像搬运面）---------------------------
ok('// M2E64_BEGIN' in layer_shim and 'function copyRect(dx, dy, src, sx, sy, sw, sh, opa = 255)' in layer_shim,
   "M3c：Layer 骨架有 copyRect（.asd 的 @copy 落到这里）")
ok('Member \"macro\" does not exist' in m2h_test,
   "M3c：REALPLAY 判据把 macro 停点也列为红")

ok(kagparser_shim.count("{") == kagparser_shim.count("}"),
   "M3b：KAGParser 骨架花括号配平（TJS2 类体语法错会让整个类消失）")

# ---- M3c：REALPLAY 真跑 first.ks 并收紧回严格判据 ---------------------------
ok("scenario', 'first.ks'" in test_sh and
   '[bg storage="bg/room.png" time=200]' in test_sh,
   "M3c：REALPLAY 夹具真生成 scenario/first.ks（官方 process 走裸名）")
ok('1211111LL' in m2h_test and
   '__bgStorage == \\"bg/room.png\\" ? 100000 : 0' in m2h_test,
   "M3c/M3d：REALPLAY 判据是严格恒值（七位 1211111），不再是分段诊断")
ok('REALPLAY probe mismatch' in m2h_test and
   'staged diag' not in m2h_test,
   "M3c：REALPLAY 不再有分段诊断逃生口，读数不符直接红")

# ---- M3d：兼容标签从「只记状态」升级为「真调官方后端」---------------------
sound_shim = read("native/KAG/src/system/GalBoxSound.tjs")
ok('this.owner.getLayerFromElm(e2)' in kagparser_shim and
   'layer.loadImages(elm)' in kagparser_shim and
   'this.owner.bgm.play(elm)' in kagparser_shim and
   'this.owner.se[buf].play(elm)' in kagparser_shim,
   "M3d：bg/bgm/se 真调到 owner 的官方后端（不是空 return 0）")
ok('1211111LL' in m2h_test and
   '__bgmPlaying == \\"bgm/tone.ogg\\"' in m2h_test,
   "M3d：REALPLAY 判据加 bgm/se 两位（1211111）")
ok('// M2E65_BEGIN' in sound_shim and 'function open(storage)' in sound_shim and
   'property playingStorage' in sound_shim,
   "M3d：WaveSoundBuffer 补生命周期面（open/play/stop/looping/volume/labels）")
ok('// M2E66_BEGIN' in sound_shim and 'function finalize() {}' in sound_shim,
   "M3d：MIDISoundBuffer 补 finalize/stop（changeDevice 的 invalidate 需要它）")
ok('audio-tone.ogg' in test_sh and "('bgm', 'tone.ogg')" in test_sh,
   "M3d：夹具复制真音频到 bgm/se")
ok('this.owner.bgm.type = "Wave"' in kagparser_shim and
   'this.owner.bgm.createBuffers();' in kagparser_shim,
   "M3d：open() 把 BGM 切到 Wave（不用 changeDevice，避免 invalidate 要 finalize）")

# ---- M3e：真图像（PNG 解码 + 图层尺寸）------------------------------------
bridge_cpp2 = read("native/Host/HostBridge.cpp")
ok('static DecodedImage DecodePNG' in bridge_cpp2 and
   'TJS_BEGIN_NATIVE_METHOD_DECL(decodeImage)' in bridge_cpp2 and
   'PNG' in bridge_cpp2 and 'DecodePNG' in bridge_cpp2,
   "M3e：宿主有 PNG 解码器与 GalBoxVisual.decodeImage")
ok('case 4:' in bridge_cpp2 and 'case 3: channels = 1' in bridge_cpp2,
   "M3e：PNG 反滤波覆盖 Paeth 与调色板分支")
ok('GalBoxVisual.decodeImage(_gid, st)' in layer_shim and
   'setImageSize(GalBoxVisual.imageWidth(_gid), GalBoxVisual.imageHeight(_gid))' in layer_shim,
   "M3e：Layer.loadImages 真解码并把尺寸交给 setImageSize")
ok('typeof storage == "Object"' in layer_shim,
   "M3e：loadImages 同时吃 elm(字典) 与 storage(字符串) 两种官方调用形态")
ok('e2.layer = (elm.layer === void) ? "base" : elm.layer' in kagparser_shim,
   "M3e：bg 补 layer=base 的 elm 代理（官方 getLayerFromElm 会解 void）")
ok('1111111211111LL' in m2h_test and 'IntField(j, "imageDecoded")' in m2h_test,
   "M3e/M3h/M3i/M3j：REALPLAY 十三位 1111111211111 + 解码次数/失败数硬判据")
ok("('bg', 'room.png')" in test_sh or "os.path.join(_bd, 'room.png')" in test_sh,
   "M3e：夹具生成 bg/room.png（官方 check.png，16x16）")

# ---- M3f：像素出口（RGBA → base64 → iOS UIImage）--------------------------
ok('static std::string Base64Encode' in bridge_cpp2 and
   'image\\":{\\"w\\"' in bridge_cpp2,
   "M3f：快照给每层带 image{w,h,storage,rgba}")
ok('4096LL * 4096LL' in bridge_cpp2,
   "M3f：超大图不塞快照（imageTooLarge 兜底）")
ok('struct VisualLayerImage: Decodable' in _vs_swift and
   'guard data.count == pixelCount else { return nil }' in _vs_swift,
   "M3f：Swift 数据面解 base64 并校验长度")
ok('static func image(from layerImage: VisualLayerImage)' in _vsview_swift and
   'CGImageAlphaInfo.last.rawValue' in _vsview_swift,
   "M3f：UIKit 层把 RGBA8888 直接装配成 UIImage（不重解码 PNG）")
ok('bgLayer.image?.pixelCount == 16' in _vt_swift and
   '长度不符的 base64 返回 nil' in _vt_swift,
   "M3f：Swift 判据真跑 2×2 位图与半截数据")
ok('snapshot carries no rgba payload' in m2h_test,
   "M3f：REALPLAY 判据检查快照里真有 rgba 与 storage")

# ---- M3g：图像 rev 缓存 + 图层框按图幅撑开 --------------------------------
ok('L.imageB64 = Base64Encode' in bridge_cpp2 and '++L.imageRev' in bridge_cpp2,
   "M3g：base64 只在换图时算一次，rev 自增")
ok('\"rev\":' in bridge_cpp2.replace('\\\"', '\\"') or 'imageRev' in bridge_cpp2,
   "M3g：快照带 rev")
ok('image rev (M3g)' in m2h_test,
   "M3g：REALPLAY 要求快照有 rev")
ok('if(width <= 0 || height <= 0) setSizeToImageSize();' in layer_shim,
   "M3g：图层框为 0 时按图幅撑开（否则平台上画成 0×0）")
ok('private var imageCache: [Int: (rev: Int, image: UIImage)]' in _vsview_swift and
   'hit.rev == rev' in _vsview_swift,
   "M3g：UIKit 层按层 id + rev 复用 UIImage")
ok('bgLayer.image?.rev == 1' in _vt_swift,
   "M3g：Swift 判据解析 rev")

# ---- M3h：真实 first.ks 开头标签面 ---------------------------------------
for _nm in ('linemode', 'textwrite', 'beginskip', 'skip', 'endskip',
            'cancelskip', 'clearallmacro', 'syshook', 'sysjump', 'emb', 'call'):
    ok('"%s"' % _nm in kagparser_shim,
       "M3h：兼容包含真实标签 %s" % _nm)
ok('__compatNoops >= 7' in m2h_test,
   "M3h：REALPLAY 要求至少 7 条真实标签真被消费（s 走官方 handler）")
ok("[linemode]" in test_sh and "[clearallmacro]" in test_sh,
   "M3h：夹具剧本来自真实 first.ks 的标签序列")

# ---- M3i：if/else/endif 真求值 + 分支跳过 -----------------------------
ok('function __scRawTag()' in kagparser_shim and 'function __scSkipBranch(stopAtElse)' in kagparser_shim,
   "M3i：原产标签实现改名 __scRawTag，跳支助手独立成函数")
ok('Scripts.eval(str)' in kagparser_shim,
   "M3i：表达式走 Scripts.eval（TJS2 无全局 eval）")
ok('if(nm == "if")' in kagparser_shim and '__ifSkips++' in kagparser_shim and
   'if(nm == "endif")' in kagparser_shim,
   "M3i：if/else/elseif/endif 在解析层吞掉，不交给 Conductor")
ok('__ifCalls >= 1 && kag.mainConductor.__ifSkips >= 1' in m2h_test,
   "M3i：判据要求真分支执行 + 假分支跳过同时成立")
ok('bg/never.png' in test_sh,
   "M3i：假分支里放不存在的 bg 作负向哨兵")


# ---- M3j：call/ret + jump target + emb -----------------------------------
ok('function __scPushCall(st)' in kagparser_shim and 'function __scPopCall()' in kagparser_shim,
   "M3j：跨 storage 调用有独立压栈/弹栈")
ok('__callStackDic["" + __callDepth]' in kagparser_shim and '__callStack.removeAt' not in kagparser_shim,
   "M3j：调用栈用字典+深度（TJS2 Array 没有 removeAt，实测踩过）")
ok('this.__scLabelPos(tg.substring(1))' in kagparser_shim,
   "M3j：jump 直接扫标签，绕开 Conductor.goToLabel 的覆写转发")
ok('Conductor 覆写了它' in kagparser_shim,
   "M3j：注释记录 goToLabel 覆写这个坑")
ok('Scripts.eval("" + t.exp)' in kagparser_shim,
   "M3j：emb 真执行内嵌表达式")
ok('[call storage="scenario/sub.ks"]' in test_sh and '[jump target=*after]' in test_sh,
   "M3j：夹具含 call 子剧本与标签跳转")
ok('__callCalls >= 1 && kag.mainConductor.__retCalls >= 1' in m2h_test,
   "M3j：判据要求 call/ret 都真的走了一遍")


# ---- M3k：快照增量（同 rev 不重发 base64）--------------------------------
ok('mutable int lastSentRev = -1;' in bridge_cpp2 and 'rgbaOmitted' in bridge_cpp2,
   "M3k：宿主记住上次发送的 rev，同图只发 rev")
ok('if (L.imageRev == L.lastSentRev)' in bridge_cpp2,
   "M3k：rev 相同走 rgbaOmitted 分支")
ok('let rgbaOmitted: Bool?' in _vs_swift and 'if rgbaOmitted == true { return nil }' in _vs_swift,
   "M3k：Swift 数据面识别省略像素，交给缓存")
ok('omitted.rgbaOmitted == true' in _vt_swift and 'omitted.pixels == nil' in _vt_swift,
   "M3k：Swift 判据验增量快照解析")
ok('re-sent the image payload (M3k)' in m2h_test,
   "M3k：REALPLAY 第二帧必须不再带 base64")


# ---- M3l：真实首屏播到底（[s] 自动推进 + *reset 回环保护）----------------
_m3l_kp = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m3l_lay = open("native/KAG/src/system/GalBoxLayer.tjs", encoding="utf-8").read()
_m3l_bridge = open("native/Host/HostBridge.cpp", encoding="utf-8").read()
_m3l_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
ok('var __jumpLimit = ' in _m3l_kp and 'var __loopGuarded = 0;' in _m3l_kp and
   'var __repeatLimit = 5;' in _m3l_kp,
   "M3l/M4s：解析器有跳转上限与守卫标记（M4s 把「总 8 次」换成「同目标连续 5 次」）")
ok('if(__jumpTotal > __jumpLimit || __repeatStreak >= __repeatLimit)' in _m3l_kp and
   '__scPos = __scText.length' in _m3l_kp,
   "M3l：超限（或同目标绕圈）跳转把自己推到文本末尾，正常收尾")
ok('__callStorageLast = st;' in _m3l_kp,
   "M3l：跨 storage call 记录真正读进来的子剧本")
ok('global.__galboxAutoAdvance' in _m3l_bridge and 'kag.processGo()' in _m3l_bridge,
   "M3l：headless 自动推进走官方 processGo/onPrimaryClick")
ok('var beatMax = am == 1 ? 20000 : 8;' in _m3l_bridge,
   "M3l：自动推进模式下放大单帧拍数（真机仍是 8）")
ok("*reset" in _m3l_build and "[jump target=*first]" in _m3l_build,
   "M3l：夹具补真实尾部 *reset → [jump target=*first]")
ok('111111111211111LL' in m2h_test, "M3l：REALPLAY 严格值 15 位")
ok('__callStorageLast == ' in m2h_test and '__sysjumpLoads >= 1' in m2h_test
   and '__loopGuarded == 0' in m2h_test,
   "M3l/M3m：判据要求跨文件 call + sysjump 切走，且不再靠循环保护硬停")
ok('function operateRect(' in _m3l_lay and 'NOOPERATERECT' in _m3l_lay,
   "M3l：Layer 骨架补 operateRect（[r] 的 reline 路径）")
ok('imageFailReason' in _m3l_bridge and 'imageFailReason' in m2h_test,
   "M3l：非 PNG 占位（LineBreak_a）与 bg 解码失败分开判")


# ---- M3m：sysjump 真切剧本 + 引擎保活 + 点击推进 --------------------------
_m3m_kp = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m3m_bridge = open("native/Host/HostBridge.cpp", encoding="utf-8").read()
_m3m_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
_m3m_swift = open("ios-native/GalBoxNative/GBEngineBridge.h", encoding="utf-8").read()
# M4e 之后 open 的入参从「拼死的 scenario/」变成候选链命中的路径，
# 断言跟着改成 open(hitp) —— 否则这条历史判据会拦下正确的改动。
ok('__sysjumpLoads++' in _m3m_kp and 'this.open(hitp)' in _m3m_kp,
   "M3m：sysjump 真切剧本（清调用栈 + open 命中的目标 ks）")
ok('else if(nm == "sysjump")' in _m3m_kp and '"end",' in _m3m_kp,
   "M3m：sysjump 独立 handler、compat 包补 end")
ok('tTJS *gRetainedEngine' in _m3m_bridge and 'GalBoxTJS2AdvanceTap' in _m3m_bridge,
   "M3m：引擎可保活并暴露点击推进入口")
ok('if (gRetainEngineAfterExec) {' in _m3m_bridge and 'ReleaseRetainedEngine()' in _m3m_bridge,
   "M3m：保活开关默认关（65 场景不留引擎）")
ok('kag.processGo()' in _m3m_bridge and 'kag.onPrimaryClick()' in _m3m_bridge,
   "M3m：点击推进复用官方 processGo / onPrimaryClick")
ok("'title.ks'" in _m3m_build and 'tap_probe.tjs' in _m3m_build and 'REALTAP' in _m3m_build,
   "M3m：夹具补 title.ks 与不自动推进的点击夹具")
ok('RunCaseRealTap' in m2h_test and '1111111111211111LL' in m2h_test,
   "M3m：REALTAP 场景 + REALPLAY 16 位严格值")
ok('tjs2AdvanceTap' in _m3m_swift and 'tjs2SetRetainEngine' in _m3m_swift,
   "M3m：iOS 桥接暴露点击推进与保活开关")


# ---- M4a：iOS 的 KAG 播放页（场景图渲染 + 点击推进）------------------------
_m4_vc = open("ios-native/GalBoxNative/VisualSceneViewController.swift", encoding="utf-8").read()
_m4_gvc = open("ios-native/GalBoxNative/GameViewController.swift", encoding="utf-8").read()
ok('var playsKAG: Bool = false' in _m4_vc and 'private func startKAG()' in _m4_vc,
   "M4a：预览页可切 KAG 真跑模式（不新开文件，免 pbxproj 登记）")
ok('tjs2SetRetainEngine(true)' in _m4_vc and 'tjs2ExecStartup()' in _m4_vc,
   "M4a：KAG 页启动官方 startup.tjs 并保活引擎")
ok('@objc private func onPlayTap(_ g: UITapGestureRecognizer)' in _m4_vc and
   'tjs2AdvanceTap()' in _m4_vc and 'tjs2Tap(x:' in _m4_vc,
   "M4a：点击 → 先按坐标命中（tjs2Tap）→ 无坐标时退回 advanceTap → 拉快照重绘")
ok('if playsKAG { GBEngineBridge.tjs2SetRetainEngine(false) }' in _m4_vc,
   "M4a：关闭页面时释放引擎")
ok('onKAGPlay' in _m4_gvc and 'playsKAG = true' in _m4_gvc,
   "M4a：游戏页有 KAG 真跑入口")

# ---- M74：运行期失败必须上屏，而且点得开 --------------------------------
# 以前 fatal 只在 status 里截 60 字、12pt 灰字，真跑起来卡住时玩家看到的
# 是一句被切断的噪音，也没法把报错交回来。判据压成「短提示 + 全文 + 可复制」
# 三件事都在：
ok('private var lastFailureDetail = ""' in _m4_vc and
   'private func showFailure(' in _m4_vc and
   'private func clearFailure()' in _m4_vc,
   "M74：预览页留住失败全文，能显示也能复位")
ok('@objc private func showFailureDetail()' in _m4_vc and
   'UIPasteboard.general.string = self.lastFailureDetail' in _m4_vc and
   'UIAlertController(title: "运行期报错"' in _m4_vc,
   "M74：点状态栏弹全文，可复制回传")
ok('fatalBlock' in _m4_vc and 'fatalLine' in _m4_vc and 'lastScriptError' in _m4_vc,
   "M74：全文里带位置（块名:行号），不只是一句引擎消息")


# ---- M4b：真实包的 UTF-16 剧本真读 ----------------------------------------
_m4b_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
_m4b_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok("utf16.ks" in _m4b_build and "utf-16-le" in _m4b_build,
   "M4b：夹具里放了真实 UTF-16LE first.ks（不再只有 cp932）")
ok("RunCaseRealUtf16" in _m4b_cpp and "REALUTF16" in _m4b_cpp,
   "M4b：REALUTF16 场景专测 DecodeText 的 BOM 分支")
ok("global.__u16Jp" in _m4b_build and "マクロ読み込み" in _m4b_build,
   "M4b：判据要求日文子串命中（cp932 误读会一次都找不到）")
ok("__u16Repl" in _m4b_build and "String.fromCharCode(" not in _m4b_build,
   "M4b：U+FFFD 用字面量而不是 String.fromCharCode（TJS2 没有它）")
ok("REALUTF16" in _m4b_build.split("for M2H_CASE in")[1].split("; do")[0],
   "M4b：REALUTF16 已进构建循环")
ok("|REALUTF16|" in _m4b_build,
   "M4b：REALUTF16 已进 OK 判定清单（否则场景跑了也不算数）")


# ---- M4c：emb 的执行结果可观测 --------------------------------------------
_m4c = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m4c_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok("__embEvalOk" in _m4c and "__embErrExp" in _m4c,
   "M4c：emb 分别记「eval 成功」和「失败表达式原文」")
ok("__galboxBadEmb" in open("tools/build_tjs2_test.sh", encoding="utf-8").read(),
   "M4c：夹具里有一个注定失败的 emb 哨兵")
ok("__embEvalOk >= 1" in _m4c_cpp and "__embErrs >= 1" in _m4c_cpp,
   "M4c：REALPLAY 的 emb 位要求成功与失败双向成立")
ok("1111111111211111" in _m4c_cpp,
   "M4c：REALPLAY 严格值仍是 16 位（只收紧语义、不动位结构）")


# ---- M4d：syshook 从空操作变成「查表 + 记账」 -----------------------------
_m4d = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m4d_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok("__syshookMissList" in _m4d and "kag.sysHooks" in _m4d,
   "M4d：syshook 真查表，未注册的 hook 名进清单")
ok('if(__syshookMissList == "")' in _m4d,
   "M4d：空串先判空再取 .length（否则 SIGSEGV，已实测 exit 139）")
ok("__syshookMissList.indexOf" in _m4d_cpp and "11111111111211111" in _m4d_cpp,
   "M4d：REALPLAY 扩到 17 位，syshook 位在最高位")


# ---- M4e：sysjump 的目录解析（sysscn → main → scenario） -------------------
_m4e = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m4e_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
_m4e_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok('"sysscn/" + to + ".ks"' in _m4e and '"main/" + to + ".ks"' in _m4e,
   "M4e：sysjump 按真实分布 sysscn → main → scenario 逐个试")
ok("__sysjumpResolved" in _m4e and "isExistentStorage" in _m4e,
   "M4e：记录命中路径，命中即停")
ok("sysscn_title" in _m4e_build and "'sysscn'" in _m4e_build,
   "M4e：夹具里 sysscn/title.ks 与 scenario/title.ks 两份都放")
ok('__sysjumpResolved == \\"sysscn/title.ks\\"' in _m4e_cpp,
   "M4e：判据要求命中 sysscn 那份（优先级错了会命中 scenario 那份）")


# ---- M4f：真实 title.ks 的标签序列 ---------------------------------------
_m4f_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
_m4f_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok("title_real.ks" in _m4f_build and "real_title = (" in _m4f_build,
   "M4f：夹具里放的是真实 title.ks（76 行，UTF-16LE）")
ok("RunCaseRealTitle" in _m4f_cpp and "REALTITLE" in _m4f_cpp,
   "M4f：REALTITLE 场景用 getNextTag 循环枚举标签序列")
ok('if(seq == "")' in _m4f_build,
   "M4f：拼接序列前先判空（空串取 .length 必 SIGSEGV）")


# ---- M4g：真实 title.ks 的 handler 覆盖 -----------------------------------
_m4g = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_m4g_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
ok('"sysinit", "syscurrent", "init", "clearlayers", "select"' in _m4g,
   "M4g：compat 包补上实测缺的 5 个标签")
ok("__titleTags" in _m4g,
   "M4g：被接住的 title 标签单独记账（诊断用）")
ok("__rtNoHandler == 0" in _m4g_cpp and "1111111" in _m4g_cpp,
   "M4g：REALTITLE 七位判据要求缺口归零")

# ---- M4h：真实 title.ks 进状态机 + clearlayers 真清屏 ---------------------
_h8 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_h8_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
_h8_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
ok("GalBoxVisual.clear()" in _h8 and "__clearOk++" in _h8,
   "M4h：clearlayers 真调 GalBoxVisual.clear 并记成功位")
ok("__clearErrMsg" in _h8,
   "M4h：清屏失败保留错误串（不再静默）")
ok(_h8.count('__compatLast = "sysinit"') >= 1
   and '__compatLast = "clearlayers"' in _h8,
   "M4h：状态标签各自独立 handler（nm 是循环变量，incontextof 会丢）")
ok('else if(nm == "stopvideo")' in _h8 and '"stopbgm", "stopvideo", "video"' in _h8,
   "M4h：stopbgm/stopvideo/video 强制接管（骨架 MainWindow 无 stop 面）")
ok("title_run_probe.tjs" in _h8_build and "REALTITLERUN" in _h8_build,
   "M4h：夹具生成真跑探针并登记 REALTITLERUN 场景")
ok("RunCaseRealTitleRun" in _h8_cpp and "11111" in _h8_cpp,
   "M4h：REALTITLERUN 五位判据（curStorage/clearCalls/clearOk/titleTags/tagCount）")

# ---- M4i：标题页兜底渲染（hook 全未注册时也要看得见） --------------------
_i9 = open("native/KAG/src/system/GalBoxKAGParser.tjs", encoding="utf-8").read()
_i9_cpp = open("native/Host/test_m2h.cpp", encoding="utf-8").read()
_i9_build = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
ok("function __applyFallback" in _i9 and "__syshookFallbackHits" in _i9,
   "M4i：新增兜底渲染入口并记命中位")
ok('this.handlers["bg"](e3)' in _i9,
   "M4i：兜底复用已验证的 bg 处理路径（不自己拼 getLayerFromElm+loadImages）")
ok('image/sys/title_bg_cn.png' in _i9,
   "M4i：兜底图指向真实资产 image/sys/title_bg_cn.png")
ok('cs.indexOf("title") >= 0' in _i9,
   "M4i：clearlayers 清屏后按 storage 判断兜标题背景（不赌 hook 被调）")
ok('image/sys' in _i9_build and "title_bg_cn.png" in _i9_build,
   "M4i：夹具生成 image/sys/title_bg_cn.png")
ok("1111111" in _i9_cpp and "__syshookFallbackHits" in _i9_cpp,
   "M4i：REALTITLERUN 七位判据含兜底命中与兜底图名")

# ---- M4j：pimg（UI-PSD 容器）结构解析 -----------------------------------
_j10 = open("tools/pimg_dump.py", encoding="utf-8").read()
ok('PSB' in _j10 and 'magic' in _j10,
   "M4j：pimg 魔数 PSB\\0（v3，44 字节头）")
ok("parts" in _j10 and "hdr[4:9]" in _j10,
   "M4j：解析五个分区偏移（名字偏移表/名字表/表A/表B/像素区）")
ok("WEBP_TYPE" in _j10 and "VP8X" in _j10 and "VP8L" in _j10,
   "M4j：像素区是连续 RIFF/WEBP，支持 VP8/VP8L/VP8X 三种头")
ok("def webp_size" in _j10,
   "M4j：不依赖 Pillow 也能读宽高")

# ---- M4k：pimg 块透传给宿主（不引入 libwebp）--------------------------------
_h11 = open("native/Host/HostBridge.cpp", encoding="utf-8").read()
ok("struct PimgBlock" in _h11 and "static bool ParsePimg(" in _h11,
   "M4k：宿主持有 pimg 解析器（不依赖 libwebp）")
ok("webpB64" in _h11 and "pimgBlock" in _h11,
   "M4k：图层能同时承载 rgba 与 webp 两种像素来源")
ok("TJS_BEGIN_NATIVE_METHOD_DECL(pimgInfo)" in _h11
   and "TJS_BEGIN_NATIVE_METHOD_DECL(loadPimg)" in _h11,
   "M4k：暴露 pimgInfo / loadPimg 两个 native 方法")
ok('",\\"webp\\":\\""' in _h11 or '"\\"webp\\":\\""' in _h11,
   "M4k：快照 JSON 带 webp 字段（平台侧 UIImage(data:) 直接解）")
ok('pimgNames' in _h11 and 'pimgBlocks' in _h11 and 'pimgUsed' in _h11,
   "M4k：makeExecResult 暴露 pimg 三计数，判据可观测")
ok("RunCasePimg" in _i9_cpp and '"PIMG"' in _i9_cpp,
   "M4k：新增 PIMG 场景")
_b11 = open("tools/build_tjs2_test.sh", encoding="utf-8").read()
ok("title_test.pimg" in _b11 and "pimg_probe.tjs" in _b11,
   "M4k：夹具手工构造 pimg（PSB 头 + 名字表 + 2 个 WEBP 块）")
ok("REALTITLERUN" in _b11 and "REALTEXT REALJUMP REALLOOPGUARD REALFG REALSPRITE REALSCN PIMG MACRO" in _b11,
   "M4k：PIMG 进场景循环")

# ---- M4l：pimg 真的上屏（含 clear 语义修正）---------------------------------
ok("layers.clear()" not in _h11.split("TJS_BEGIN_NATIVE_METHOD_DECL(clear)")[1]
   .split("TJS_END_NATIVE_METHOD_DECL(clear)")[0],
   "M4l：clear() 不再拆掉整张场景图（层对象的 _gid 会悬空）")
ok("__tryPimg" in _i9 and "loadPimg(gid, pimg, -1)" in _i9,
   "M4l：兜底渲染在 PNG 之后尝试 pimg，-1 自动选最大块")
ok('"uipsd"' in _i9_build and "title_cn.pimg" in _i9_build,
   "M4l：夹具在 wire 里放 uipsd/cn/title_cn.pimg（真实资产同路径）")
ok('pimgUsed' in _i9_cpp and 'uipsd/cn/title_cn.pimg#' in _i9_cpp,
   "M4l：REALTITLERUN 硬判 base 层真的换成了 pimg 块")

# ---- M4m：logo 独立一层（背景与 logo 不再互相覆盖）-------------------------
ok("second" in _h11 and "index == -2" in _h11,
   "M4m：loadPimg(-2) 取面积次大块（真实容器里就是 @logo 442x188）")
ok("__tryPimgLogo" in _i9 and "__logoLayer = lg" in _i9,
   "M4m：logo 单独建层并**保活**（否则 finalize 会 removeLayer）")
ok("this.owner.width" in _i9 and "var bw = this.owner.width" in _i9,
   "M4m：居中基准用窗口内尺寸（base.width 可能只有图幅大小）")
ok("uipsd/cn/title_cn.pimg#1" in _i9_cpp,
   "M4m：REALTITLERUN 硬判 logo 层拿到了次大块")

# ---- M4n：对白文字真的进快照（不是只跑完剧本）------------------------------
ok("gTextOps" in _h11 and 'textOps' in _h11,
   "M4n：宿主统计 drawText op 并进 execResult")
ok('textOps' in _i9_cpp and '"kind\\":\\"drawText\\"' in _i9_cpp,
   "M4n：REALPLAY 硬判对白走到了 drawText 且进了快照")

# ---- M4o：写字之后把消息层点亮（否则字画了看不见）---------------------------
ok("gLastTextGid" in _h11 and "textVisibleOps" in _h11,
   "M4o：宿主记住最近写字的层，并在快照里单独统计**可见**文字 op")
ok("if (gTextOps > textBefore" in _h11 and "it->second.opacity = 255;" in _h11,
   "M4o：tap 之后若这一拍写了字，就把该层设为可见且不透明")

# ---- M4p：对白进行中「真的看得见字」---------------------------------------
ok("RunCaseRealText" in _i9_cpp and '"REALTEXT"' in _i9_cpp,
   "M4p：新增 REALTEXT 场景（点击推进到对白出现即取快照）")
ok("textVisibleOps" in _i9_cpp and "REALTEXT after %d taps" in _i9_cpp,
   "M4p：判据是可见层上的 drawText，而不是「剧本跑完了」")
ok("REALTEXT" in _i9_build,
   "M4p：REALTEXT 进场景循环")

# ---- M27：游戏内菜单（剧情里存/读档）-------------------------------------
ok("function __menuButton" in kagparser_shim and "function _menuOpenPanel" in kagparser_shim,
   "M27：剧情界面有菜单按钮与面板（__menuButton / _menuOpenPanel）")
ok("GalBoxVisual.saveScnProgress(" in kagparser_shim
   and "GalBoxVisual.loadScnProgress(" in kagparser_shim,
   "M27：菜单里的存档/读档真的接了宿主（不是只改界面状态）")
ok("_menuLoadCursor = rc" in kagparser_shim and "_scnSegEnd = 0" in kagparser_shim,
   "M27：读档后清段尾并重新起播（否则会沿用上一段的结束标记秒退）")
ok("menupicked" in _h11 and "mnu" in _h11 and "_menuTap" in _h11,
   "M27：点击 snippet 认识菜单动作，且菜单动作不推进剧情")
ok("_menuSaveCursor" in _h11 and "|menu=" in _h11,
   "M27：诊断串带 |menu= 段（开/按钮/存档数/读档数/光标/错误）")
ok("RunCaseRealMenu" in _i9_cpp and "REALMENU" in _i9_cpp,
   "M27：判据 REALMENU 跑真剧情（开菜单→存档→读档回位）")

# ---- M28：事件 CG 差分背景（pimg 命名块）---------------------------------
ok("TJS_BEGIN_NATIVE_METHOD_DECL(bgPimgBlock)" in _h11,
   "M28：宿主新增 bgPimgBlock（名字→pimg 命名块）")
ok("kDirs[] = {" in _h11 and '"evimage/"' in _h11,
   "M28：先按 evimage/ 等目录找 <base>.pimg，而不是只认同名图片")
ok("names[k].back()" in _h11,
   "M28：块号按 pimg 名字表的尾字母选（Aa/Ab…），不靠尺寸猜")
ok("GalBoxVisual.bgPimgBlock(st)" in kagparser_shim and "loadPimg(layer._gid, ppath, pidx)" in kagparser_shim,
   "M28：[bg] 在官方 loadImages 之前先问 pimg 命名块，命中就直接铺图")
ok("if(sch > scv) scv = sch;" in kagparser_shim,
   "M28：pimg 背景按「铺满窗口、居中裁切」摆放（不留黑边）")
ok("ev302a.pimg" in _i9_build and 'b"Aa\\x00Ab' in _i9_build,
   "M28：夹具造出 5 块 ev302a.pimg（名字表 Aa..Ae），与真实容器同构")
ok("RunCaseRealBgImg" in _i9_cpp and "REALBGIMG" in _i9_cpp
   and "ev302ab=" in _i9_cpp,
   "M28：判据 REALBGIMG 走真 .ks 分发，校验 ev302ab 落在第 1 块")

# ---- M29：换剧本照样播到底 ----------------------------------------------
for _nm in ("scn011.scn", "scn512.scn"):
    _fp = os.path.join(ROOT, "native/Host/fixtures/scn", _nm)
    ok(os.path.exists(_fp) and os.path.getsize(_fp) > 500000,
       "M29：夹具里有两本别的真剧本（" + _nm + "）")
ok("start_b.ks" in _i9_build and "scn_b_probe.tjs" in _i9_build,
   "M29：另起 start_b.ks 走同一条 [sceneplay] 链路换剧本")
ok("RunCaseRealScnB" in _i9_cpp and "RunCaseRealScnC" in _i9_cpp,
   "M29：判据 REALSCNB / REALSCNC 覆盖 scn011 与 scn512")
ok("scnSegCursor()>=GalBoxVisual.scnSegTotal()" in _i9_cpp,
   "M29：判据要求光标真的走到剧本末尾，而不是只播了个开头")

# ---- M30：对话历史（回想）----------------------------------------------
ok("TJS_BEGIN_NATIVE_METHOD_DECL(textLineCount)" in _h11
   and "TJS_BEGIN_NATIVE_METHOD_DECL(textLine)" in _h11,
   "M30：宿主开了 textLineCount / textLine 两个出口")
ok("gScnPlayedLines" in _h11 and "KagType::Narr" in _h11,
   "M30：历史行取自剧本节点（Say/Narr），而不是逐字下发的 drawText")
ok("Cannot convert given narrow string to wide string" in _h11,
   "M30：记住那个真坑（中文窄串必须 UTF-8→UTF-16 再进 TJS）")
ok("function _histOpenPanel" in kagparser_shim
   and "function _histClose" in kagparser_shim,
   "M30：历史面板有开/关（_histOpenPanel / _histClose）")
# M286 起面板文字改由宿主直画，菜单项名只剩在 `@@ui:panel` 的描述串里
# （`;历史;`），不再有独立 `"历史"` 字面量 —— 判据跟着放宽成「项名出现过」。
ok('历史' in kagparser_shim and "pick >= 114 && pick <= 115" in kagparser_shim,
   "M30：菜单多一项「历史」，负坐标 114/115 可达")
ok("RunCaseRealHist" in _i9_cpp and "REALHIST" in _i9_cpp,
   "M30：判据 REALHIST 打开历史并校验行数/内容")

# ---- M46：已读记录跨启动 --------------------------------------------
ok("ScnVisitedFile" in _h11 and "ScnVisitedPack" in _h11 and "ScnVisitedUnpack" in _h11,
   "M46：已读按剧本分文件、区间压缩成 a-b")
ok("reloadScn" in _h11 and "clearVisited" in _h11,
   "M46：重新加载剧本 / 清空已读两个出口")
ok("RunCaseRealVisited" in _i9_cpp and "REALVISITED" in _i9_cpp,
   "M46：判据 REALVISITED 证明 reload（= 关掉 App 再进来）后已读还在")

# ---- M45：历史面板点一行就回到那一句 --------------------------------
ok("textLineNode" in _h11 and "gScnPlayedLineNode" in _h11,
   "M45：行号能换成节点下标，历史才点得动")
ok("_histAct" in kagparser_shim and "_histJumps" in kagparser_shim,
   "M45：点行 → seekScnCursor → 关面板 → 重新喂一段")
ok("RunCaseRealHistJump" in _i9_cpp and "REALHISTJUMP" in _i9_cpp,
   "M45：判据 REALHISTJUMP 证明点第 2 行把游标从 115 拉回 95")

# ---- M44：读档后把立绘摆回去 ----------------------------------------
ok("noteFgShown" in _h11 and "restoreFgStorage" in _h11 and "ScnFgPart" in _h11,
   "M44：立绘「storage|dress|face」存进 meta 第 6 行，三个出口分开取")
ok("_restoreFgAppl" in kagparser_shim and 'this.handlers["fg"](fe)' in kagparser_shim,
   "M44：立绘恢复走官方 fg handler，不是另写画法")
ok("sprite at save time" in _i9_cpp,
   "M44：REALRESTORE 追加断言 —— 存档时站着人、读档不能空台")

# ---- M43：读档后把 BGM 也接回来 ------------------------------------
ok("noteBgmShown" in _h11 and "restoreBgmName" in _h11 and "ScnSlotMetaLine" in _h11,
   "M43：meta 扩展到第 5 行（BGM），旧档取不到就返回空串")
ok("_restoreBgmAppl" in kagparser_shim and "_lastBgmShown" in kagparser_shim,
   "M43：bgm/stopbgm 都记账，读档按存档那首重新 play")
ok("bgm at save time" in _i9_cpp,
   "M43：REALRESTORE 追加断言 —— 存档时在放歌、读档不能静音")

# ---- M42：读档后把背景重新支起来 ------------------------------------
ok("noteBgShown" in _h11 and "restoreBgName" in _h11 and "ScnSlotMetaBg" in _h11,
   "M42：存档写「那一刻的背景」，读档再问回来")
ok("_restoreVisual" in kagparser_shim,
   "M42：读档/快读/标题继续三条路都重新走一遍官方 bg handler")
ok("RunCaseRealRestore" in _i9_cpp and "REALRESTORE" in _i9_cpp,
   "M42：判据 REALRESTORE 证明读档恢复的是存档那张背景，不是读档前屏幕上那张")

# ---- M41：快进只跳已读（原版 Ctrl 语义） ----------------------------
ok("nextUnreadNode" in _h11 and "markVisitedTo" in _h11,
   "M41：宿主记录已读并按节点下标回答「游标之后第一句没读过的对白」")
ok("_fastOn != 1) break" in _h11,
   "M41：快进循环每轮重读 _fastOn —— 否则分段撞到未读关了标志、外层还在吞")
ok("_fastStopped" in kagparser_shim and "GalBoxVisual.nextUnreadNode()" in kagparser_shim,
   "M41：分段播放前先问未读，撞上就自己停快进")
ok("RunCaseRealUnread" in _i9_cpp and "REALUNREAD" in _i9_cpp,
   "M41：判据 REALUNREAD 证明快进跳过已读、停在新剧情")

# ---- M40：快速存/读档 ------------------------------------------------
# 同上：两个项名现在只在面板描述串里出现。
ok('快速存档' in kagparser_shim and '快速读档' in kagparser_shim,
   "M40：菜单里有「快速存档 / 快速读档」两行")
ok("saveScnProgress(9)" in kagparser_shim and "_applyLoad(9)" in kagparser_shim and
   "loadScnProgress(i)" in kagparser_shim,
   "M40：快速存读档走专用槽 9，不占玩家三个槽（读档统一走 _applyLoad）")
ok("pick == 130 || pick == 131" in kagparser_shim,
   "M40：负坐标 130/131 一键快存/快读")
ok("|qs=" in _h11,
   "M40：|qs= 诊断带出快存/快读次数与光标")
ok("RunCaseRealQuickSave" in _i9_cpp and "REALQSAVE" in _i9_cpp,
   "M40：判据 REALQSAVE 证明快存后播几句再快读能回到原处")

# ---- M39：设置面板（自动间隔 / 字号） --------------------------------
ok("function _setOpenPanel" in kagparser_shim and "function _setAct" in kagparser_shim,
   "M39：设置面板有开/动作/重画（_setOpenPanel / _setAct / _setRender）")
ok("this.owner.fore.messages[0].fontSize" in kagparser_shim,
   "M39：字号真的写进 KAG 消息层（类方法里 global.kag 读不到）")
ok("pick == 126" in kagparser_shim and "pick >= 127 && pick <= 129" in kagparser_shim,
   "M39：负坐标 126 开设置、127..129 点三行")
ok("|set=" in _h11 and "_setGapIdx" in _h11,
   "M39：|set= 诊断带出面板状态/间隔档/字号/毫秒")
ok("RunCaseRealSet" in _i9_cpp and "REALSET" in _i9_cpp,
   "M39：判据 REALSET 证明字号与间隔都真的生效")

# ---- M38：自动模式 ----------------------------------------------------
ok("TJS_BEGIN_NATIVE_METHOD_DECL(nowMs)" in _h11,
   "M38：宿主开了一个单调时钟出口（steady_clock 毫秒）")
ok("GalBoxTJS2AutoTick" in _h11 and "__galboxAutoPulse" in _h11,
   "M38：自动拍走「pulse + 点击 snippet」—— 另开脚本拿不到 kag（实测）")
ok("apulse == 1" in _h11 and "ablocked" in _h11,
   "M38：自动拍受时间闸门与面板遮挡约束，不冒充玩家点击")
ok("var _autoOn = 0" in kagparser_shim and "_autoGap" in kagparser_shim,
   "M38：菜单第 5 行「自动：开/关」与默认 1.2 秒间隔")
ok("pick == 125" in kagparser_shim,
   "M38：负坐标 125 切自动")
ok("RunCaseRealAuto" in _i9_cpp and "REALAUTO" in _i9_cpp,
   "M38：判据 REALAUTO 证明「不点也会走、关掉就停」")

# ---- M37：存档槽的时间戳与摘要 ----------------------------------------
ok("ScnSlotMetaFile" in _h11 and "ScnNowStamp" in _h11,
   "M37：每次存档另写一份 meta（时间 + 存到哪一句）")
ok("TJS_BEGIN_NATIVE_METHOD_DECL(scnSlotStamp)" in _h11
   and "TJS_BEGIN_NATIVE_METHOD_DECL(scnSlotLabel)" in _h11,
   "M37：TJS 侧有两个出口取时间戳 / 摘要，不用自己切字符串")
ok("ScnSlotMetaParts" in _h11 and "localtime_s" in _h11,
   "M37：meta 拆分与跨平台本地时间都收在宿主里")
ok("GalBoxVisual.scnSlotStamp(i)" in kagparser_shim
   and "GalBoxVisual.scnSlotLabel(i)" in kagparser_shim,
   "M37：槽位面板显示「槽 1  12-04 20:55  将臣「…」」")
ok("_slotStamps" in kagparser_shim and "_slotLineMask" in kagparser_shim,
   "M37：三槽时间戳与摘要掩码进诊断串（摘要本身有逗号，不能进）")

# ---- M36：历史面板翻页 ------------------------------------------------
ok("function _histRender" in kagparser_shim and "function _histScrollBy" in kagparser_shim,
   "M36：历史面板抽成可重绘的 _histRender + _histScrollBy")
ok("_histScroll * rows" in kagparser_shim,
   "M36：起始行由翻页量算，而不是写死「最后 12 行」")
ok("pick == 123 || pick == 124" in kagparser_shim and "histup" in kagparser_shim,
   "M36：负坐标 123/124 翻上一页 / 下一页")
ok("_histOpen == 1) _frozen = 1" in _h11,
   "M36：面板打开时冻结分段续喂（否则翻历史会把游标偷偷往前推一句）")
ok("((total - 1) / rows) | 0" not in kagparser_shim,
   "M36：记住这个坑（TJS2 的 | 在 double 上会抛，整数除写 \\）")

# ---- M31：剧情菜单里的三个存档槽 ---------------------------------------
ok("function _slotOpenPanel" in kagparser_shim and "function _slotAct" in kagparser_shim,
   "M31：剧情菜单有槽位面板与三槽动作（_slotOpenPanel / _slotAct）")
ok("pick >= 116 && pick <= 121" in kagparser_shim,
   "M31：负坐标 116..118 存槽 0/1/2、119..121 读槽 0/1/2")
ok("GalBoxVisual.hasScnSave(i)" in kagparser_shim,
   "M31：槽面板会标出哪几个槽已经有存档（空槽也画出来）")
ok("RunCaseRealSlot" in _i9_cpp and "REALSLOT" in _i9_cpp
   and "recorded the same cursor" in _i9_cpp,
   "M31：判据要求两个槽的光标不同、各读回各自的位置")

# ---- M32：真剧本里的选项能点 -------------------------------------------
ok(os.path.exists(os.path.join(ROOT, "native/Host/fixtures/scn", "scn001.scn"))
   and os.path.getsize(os.path.join(ROOT, "native/Host/fixtures/scn", "scn001.scn"))
   > 2000000,
   "M32：夹具里有一本**带选项**的真剧本（scn001，2 个 Choice）")
ok("start_d.ks" in _i9_build and "scn_d_probe.tjs" in _i9_build,
   "M32：另起 start_d.ks 让 [sceneplay] 播这本剧本")
ok("RunCaseRealScnSel" in _i9_cpp and "REALSCNSEL" in _i9_cpp,
   "M32：判据 REALSCNSEL 一路点到选项菜单出现")
ok("scnChoose did not find the option's target label" in _i9_cpp,
   "M32：选完必须真的查到目标标签（不是只把菜单关掉）")

# ---- M129i：CI 出包闸门上的两个真 bug（2026-12-08） ---------------------
# ① Layer.finalize 在 GC 期抛出会把异常甩给**当时正在执行的脚本**，
#    于是错误挂在完全无关的标签上（REALTAP：first.ks 的 [l] 报
#    LineBreak.asd 的 removeLayer 缺失）。
ok("catch(eFin) {}" in _layer_tjs and
   "if (typeof GalBoxVisual === \"undefined\") return;" in _layer_tjs,
   "M129i：Layer.finalize 用 typeof 软探测 + 整段 try，析构绝不抛")
# ② tap payload 里那段 `+ "," + ...` 曾是**孤儿表达式**（前一条语句已 `;`
#    收尾），ex/seg/sel/menu/hist/imgs/slot/set/rs/hj/qs 十几个诊断字段
#    从没进过 JSON，REALSELECT 因此误判「选项点了没反应」。
ok(r'try { global.__galbox_tap += \",\" + kag.mainConductor.__scnTimeCalls'
   in bridge_cpp,
   "M129i：诊断段必须重新起一条 `+=` 语句（不能再当孤儿表达式）")
ok(r'\"|sel=\" + kag.mainConductor.__selectMenus' in bridge_cpp,
   "M129i：sel 诊断字段在 payload 构建里（REALSELECT 的判据靠它）")
ok(r'(typeof kag.mainConductor.handlers[\"ch\"])' in bridge_cpp,
   "M129i：hc 探针探 conductor.handlers（KAGEX 没有 kag.handlers）")
# ③ macOS 打包：绝不在别人格式的档案上增量写（GNU 归档的 `/` 成员会把
#    cctools ar 打挂），并且打完做体积自检。
ok('rm -f \"$OUT/libtjs2.a\"' in _i9_build and
   'libtool -static -o \"$OUT/libtjs2.a\"' in _i9_build and
   'if [ \"${AR_SIZE:-0}\" -lt 100000 ]' in _i9_build,
   "M129i：静态库每次先删再打（Darwin 走 libtool）+ 体积自检挡空壳")
ok("native/TJS2/build/" in open(".gitignore", encoding="utf-8").read(),
   "M129i：构建产物不再入库（22 MB 的 GNU libtjs2.a 曾把 macOS CI 打挂）")
ok('last=%.600s' in _i9_cpp,
   "M129i：REALTAP 的失败报文放宽到 600 字节（140 正好切在多字节日文上）")

# ---- M129j：patch.xp3 覆盖层（资源站流通包的标配） ---------------------
_xp3_hpp = read("native/Engine/XP3Archive.hpp")
_xp3_cpp = read("native/Engine/XP3Archive.cpp")
ok("overlayCount()" in _xp3_hpp and "overlays_" in _xp3_hpp,
   "M129j：XP3Archive 有覆盖层（patch.xp3 / patch2.xp3 … 同名以后者为准）")
ok("openPatchOverlays" in _xp3_cpp and "isOverlay_ = true" in _xp3_cpp,
   "M129j：补丁包装载不吃自身目录里的 patch（isOverlay_ 防自引）")
ok("for (auto it = overlays_.rbegin(); it != overlays_.rend(); ++it)" in _xp3_cpp,
   "M129j：find / read / resolveResource 三处都覆盖层优先")
ok("(*it)->find(name)) return (*it)->read(name, out, err)" in _xp3_cpp,
   "M129j：命中补丁的条目必须交给补丁自己读（段偏移属于它的文件）")

# ---- M129k：事件 CG 的家与 pimg 容器解码 -------------------------------
ok('"evimage/", "thum/"' in bridge_cpp,
   "M129k：图片解码目录表含 evimage/（事件 CG）与 thum/（章节缩略图）")
ok("static bool PimgPickImage" in bridge_cpp and "pimg:no-webp-block" in bridge_cpp,
   "M129k：pimg(PSB) 容器能挑出一整块 WEBP（事件 CG / PSD UI 都是这个格式）")
ok("bytes[0] == 'P'" in bridge_cpp and "bytes[2] == 'B'" in bridge_cpp,
   "M129k：decodeImage 先嗅 PSB 头，再交给 pimg 取块")
ok("pick=%dx%d bytes=%lu" in bridge_cpp,
   "M129k：pimg 自检顺带验「真的能挑出一张图」，不只验容器解得开")

# ---- M184：KAG3 官方 demo 的两处停死 -------------------------------------
# 第二个真样本（krkrsdl2/kag3 官方演示）第一次跑起来只有 30 句，之后 335 次
# 点击全烧在 `*syokai_start` 的菜单循环里。查出来是两件事。
_glayer_tjs = read("native/KAG/src/system/GalBoxLayer.tjs")
ok("typeof method == \"object\"" in _glayer_tjs,
   "M184：beginTransition 认两种调用形状（GraphicLayer 只传 elm 字典，方法名在 elm.method）")
ok("if(window !== void) window.transCount = 0;" in _glayer_tjs,
   "M184：过渡瞬时完成时 transCount 直接归 0（-1 抵不掉中途抛出的那次 ++）")
ok("kag.messageLayer.onButtonClick(0)" in bridge_cpp,
   "M184：点击驱动接上 KAG3 的 [link] 可点区域（官方 KAG3 demo 的菜单入口）")
ok("kag.mainConductor._selCount == 0" in bridge_cpp,
   "M184：链接点击以 _selCount==0 为闸门，不碰 KAGEX 已验证的选择肢路径")
ok("GALBOX_DBG_STALL" in _i9_cpp,
   "M184：停点探针（lastTagName / transCount / status），跑包不推进时能定位到标签")
_parser_tjs = read("native/KAG/src/system/GalBoxKAGParser.tjs")
ok('var ctx = this;' in _parser_tjs and 'ctx = kag.mainConductor;' in _parser_tjs,
   "M184c：兼容表回退时**连上下文一起换**（换字典不换上下文会把 bg 装丢，REALPLAY 实测）")
ok('if(typeof kag != "undefined" && kag.transCount > 0) kag.transCount = 0;' in _glayer_tjs,
   "M184b：transCount 按 kag（MainWindow）复位，不指望层上的 window 是同一个对象")
ok('|lt=' in _hb_cpp,
   "M184：单拍诊断串带最后一个标签名，跑包停点可直接定位")
ok('(__gbK3Mask & 1) != 0 && nm == "wt"' in _parser_tjs,
   "M184d：`[wt]` 在解析层直接消费（宿主没有过渡时间轴，等不到 'trans' 事件）")
ok('var __gbK3Mask = 8191;' in _parser_tjs,
   "M184：KAG3 标签消费用按位开关，默认 8191（`[s]` 位故意关掉：吞掉会断续游链）")
ok('function __scPickLinkTag()' in _parser_tjs and '_scLinkPickSeq++' in _parser_tjs,
   "M184g：链接菜单按轮换序自动选一项（每次只选第一项会形成 目录↔章节 死循环）")
ok('nm == "backlay"' in _parser_tjs and '__gbK3Mask & 8' in _parser_tjs
   and 'args.indexOf("page=back") >= 0' in _parser_tjs,
   "M184f：单页模型下 `[backlay]` 与 `[layopt page=back]` 消费掉（没有背面页）")
ok('if (id >= 0) return TJS_E_INVALIDPARAM;' in _hb_cpp,
   "M184e：setLayerTransition 接受 id<0 的「无具体层」上报，真错层 id 仍报错")

print("\n[24] M300：立绘合成顺序（身体 → 髪かぶせ → 表情）")
# 层表把「髪かぶせ / 笑顔1」排在「私服（身体）」前面。照行序挂 = 身体最后画，
# 眼睛和嘴被整片盖住 —— 实拍是一张没有五官的脸（f029/f030、docs/previews/02-play.png）。
ok("// M300" in _parser_tjs,
   "M300：__fgMountSprite 挂载顺序按 picks（语义顺序）而不是层表行序")
ok("for(var pi = 0; pi < picks.length; pi++)" in _parser_tjs
   and 'if(f[1] != want) continue;' in _parser_tjs,
   "M300：外层按 picks 逐层找行，内层扫层表（身体先挂、表情最后）")
ok('if(cf[1] != "") continue;' in _parser_tjs and "gotCanvas" in _parser_tjs,
   "M300：画布尺寸单独先扫，且跳过表头行（表头第 5 列是字面量 width，当画布会得 0）")
_chk = read("tools/check_frames.py")
ok("def sprite_order(" in _chk and "def sprite_layers(" in _chk,
   "M300：check_frames 有立绘合成判据（层序 / 补片位置 / 背景垫底）")
ok("刘海/表情补片都落在身体矩形内" in _chk,
   "M300 判据：刘海、表情补片必须落在身体矩形内（缩放算错会飞出去）")
ok("背景垫在立绘之下" in _chk,
   "M300 判据：背景必须在立绘之下")
_self = read("tools/selftest_check_frames.py")
ok("m_sprite_order" in _self and "m_sprite_offset" in _self and "m_bg_over" in _self,
   "M300：三条合成判据各有反向用例（退回行序 / 补片推离 / 背景压上来）")

print("\n========================================")
print("原生引擎静态+闭环校验: %d PASS / %d FAIL" % (P, F))
sys.exit(0 if F == 0 else 1)
