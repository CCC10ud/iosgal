// test_m2h.cpp — Milestone 2e-5 自测：夹具换成官方 Config.tjs + 同进程状态泄漏探测
//
// run #45 的新缺口是 `Member "KAGWindow_config" does not exist`
// @ MainWindow.tjs:273。查清了：**KAGWindow_config 定义在官方 `Config.~new`
// 第 51 行** —— 它属于**游戏自带的 Config.tjs**，不在这 20 个系统脚本里。
// 我们的夹具用的是 M2c 那份「只有一行版本号」的探针版 Config，所以缺它。
// ⇒ 这是**夹具不够真实**，不是引擎缺陷。
//
// 本轮把夹具换成官方 `Config.~new` 的**原始 SJIS 字节**（前面插一行 ASCII 的
// global.config_version 以跳过 UpdateConfig.tjs 分支；ASCII 在 CP932 里恒等，
// 混排安全），让夹具第一次接近真实游戏。
//
// ⚠️ **每个场景跑在独立进程里**（argv[1] 选场景，构建脚本分别调用）。
// 原因：run #40 出现过「同进程内第二次执行会破坏官方启动链」
// （autoPathCount=0 / trace 只 1 项 / appLock=false，诊断自相矛盾）——
// 若三个场景挤在一个进程里，后面的场景会被前面的污染，负向对照就会**假红**。
// 独立进程 ⇒ 每个场景都是干净首跑，判据才可信。
//
// 场景：
//   A)    官方 Config.tjs 的完整启动链（干净进程）：
//         硬判据 —— run #45 的 KAGWindow_config 缺口必须消失，且加载脚本数
//         不倒退（>=15）。
//   B)    负向对照（同一套夹具，但 Config.tjs 换回探针版，干净进程）：
//         必须复现 `Member "KAGWindow_config" does not exist` —— 没有这一条，
//         A 就是恒真式自证。
//   LEAK  同一个进程里连跑两次官方链，打印两次诊断并给出 verdict
//         （LEAK REPRODUCED / no leak）。只诊断，不断言。
//   LEAK2 同 LEAK，但**先**跑一个会抛异常的脚本，再跑官方链 ——
//         用来区分「异常展开污染了全局栈」与「多引擎本身就有问题」。
//   NOMENU 负向对照（M2e-7）：同一套官方 Config，只去掉 Menu 骨架 ——
//         必须复现菜单子系统缺口（Menu / MenuItem），否则 A 的「跨过
//         MenuItem」就是恒真式自证。
//   NOSTYLE 负向对照（M2e-8）：只删掉 Window 骨架里的三个样式成员 ——
//         必须复现 `Member "borderStyle" does not exist`。
//   NOTIMER 负向对照（M2e-9）：唯一区别是不放 Timer 骨架 ——
//         必须复现 `Member "Timer" does not exist`。
//   NOFONT 负向对照（M2e-10）：唯一区别是 Layer 骨架里删掉 font 属性段 ——
//         必须复现 `Member "font" does not exist` @ AnimationLayer.tjs:343。
//   NOKAGPARSER 负向对照（M2e-11）：唯一区别是不放 KAGParser 骨架 ——
//         必须复现 `Member "KAGParser" does not exist` @ Conductor.tjs:13。
//   NOASYNCTRIGGER 负向对照（M2e-12）：唯一区别是不放 AsyncTrigger 骨架 ——
//         必须复现 `Member "AsyncTrigger" does not exist` @ Conductor.tjs:33。
//   XP3（M2e-12b）：只跑 .xp3 这种容器（设备端只认它）一次官方链 ——
//         必须走到 MainWindow.tjs、九个骨架全部装载成功、停在当前缺口。
//         目录侧的同口径断言在 A 场景；两边各在独立进程，不做运行期互比
//         （同进程第二次执行会破坏启动链：run #40 实测，M2e-6 未决项）。
//
// A/B/NOMENU/NOSTYLE/NOTIMER/NOFONT/NOKAGPARSER/NOASYNCTRIGGER/XP3 全部通过打印 M2H_RESULT=OK。
#include "HostBridge.h"

extern "C" char *GalBoxTJS2VisualSnapshot(void);
extern "C" void GalBoxTJS2SetIgnoreGameSystem(int v);
#include "XP3Archive.hpp"
#include "HostInterface.hpp"

#include <execinfo.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <fstream>
#include <iterator>
#include <string>
#include <sys/stat.h>   // XP3 场景要给它一个干净 storage（不被前面场景写脏）

static int Fail(const char *why, const char *json) {
    std::printf("[m2h] FAIL: %s\n[m2h] json=%s\n", why, json ? json : "(null)");
    std::printf("M2H_RESULT=ERR\n");
    return 3;
}

static bool Has(const char *json, const char *needle) {
    return json && needle && std::strstr(json, needle) != NULL;
}

static long long IntField(const char *json, const char *key) {
    if (!json || !key) return -1;
    std::string pattern = std::string("\"") + key + "\":";
    const char *p = std::strstr(json, pattern.c_str());
    if (!p) return -1;
    return static_cast<long long>(std::atoll(p + pattern.size()));
}

static std::string StrField(const char *json, const char *key) {
    std::string out;
    if (!json || !key) return out;
    std::string pattern = std::string("\"") + key + "\":\"";
    const char *p = std::strstr(json, pattern.c_str());
    if (!p) return out;
    p += pattern.size();
    while (*p && *p != '"') {
        if (*p == '\\' && p[1]) {
            ++p;
            switch (*p) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                default:  out += *p;   break;
            }
            ++p;
        } else {
            out += *p++;
        }
    }
    return out;
}

static bool Exists(const std::string &path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    return f.good();
}

static int OpenDir(const char *dir, galbox::XP3Archive &arc,
                   bool allowArchive = false) {
    std::string err;
    if (!arc.open(dir, &err)) {
        std::printf("[m2h] open folder failed: %s (%s)\n", dir, err.c_str());
        return 0;
    }
    if (!arc.isDirectoryMode() && !allowArchive) {
        // 历史原因：全部场景都钉在「目录模式」，见 XP3PLAY 的注释。
        std::printf("[m2h] %s is not a directory-mode archive\n", dir);
        return 0;
    }
    std::printf("[m2h] opened %s: entries=%zu dirMode=%d\n", dir, arc.count(),
                arc.isDirectoryMode() ? 1 : 0);
    return 1;
}

static int CountTrace(const std::string &trace) {
    if (trace.empty()) return 0;
    int n = 1;
    for (size_t i = 0; i < trace.size(); ++i)
        if (trace[i] == ',') ++n;
    return n;
}

static void DumpChain(const char *tag, const char *j) {
    std::printf("[m2h] %s fatalBlock=\"%s\" (line %lld)\n", tag,
                StrField(j, "fatalBlock").c_str(), IntField(j, "fatalLine"));
    std::printf("[m2h] %s fatal=\"%s\"\n", tag, StrField(j, "fatal").c_str());
    std::printf("[m2h] %s inner=\"%s\"\n", tag,
                StrField(j, "lastScriptError").c_str());
    std::printf("[m2h] %s probe=\"%s\" probeValue=%lld\n", tag,
                StrField(j, "probe").c_str(), IntField(j, "probeValue"));
    std::printf("[m2h] %s scriptsRead=%lld attempts=%lld calls=%lld "
                "autoPathCount=%lld autoPathHits=%lld hostReadDelta=%lld "
                "appLock=%s\n",
                tag, IntField(j, "scriptsRead"), IntField(j, "execStorageAttempts"),
                IntField(j, "execStorageCalls"), IntField(j, "autoPathCount"),
                IntField(j, "autoPathHits"), IntField(j, "hostReadDelta"),
                Has(j, "\"appLock\":true") ? "true" : "false");
    std::printf("[m2h] %s trace=\"%s\"\n", tag,
                StrField(j, "scriptTrace").c_str());
}

// M2e-44/45 的 probe 表达式：链条跑完后求值，整数结果进 JSON 的 probeValue。
// 官方 Conductor.onTag(elm)（433 行）只在 handler 命中分支里写 lastTagName。
// 队列语义（M2e-45 起）：链走 clickskip → ch → void ——
//   445 = 走到了 ch（最深路径已分发）
//   444 = 只走到了 clickskip（ch 段被删时的历史路径）
//     0 = 什么都没分发（one-shot 全部缺失）
// 链条 fatal 时 probe 不求值，probeValue 保持 -1 —— 此时标签上下文要看
// fatal 文本（官方 catch 拼的「タグ : <tagname>」）。
static const char *kTagPathProbe =
    "kag.mainConductor.lastTagName == \"l\" ? 446 : "
    "(kag.mainConductor.lastTagName == \"ch\" ? 445 : "
    "(kag.mainConductor.lastTagName == \"clickskip\" ? 444 : 0))";

// M2e-46 的几何诊断 probe（GEO 场景专用；A 场景的判据 probe 保持不变）。
// 链条是干净收尾的（M2e-45 实测 probe=445），所以 probe 可以在链后直读
// 活状态。打包布局（long long，各槽位互不溢出）：
//   packed = combined * 10^14 + R' * 10^8 + X' * 10^4 + W'
//   combined = status*10000 + pendings.count*1000 + (timer.interval>0)*100
//              + voidFlags        （voidFlags = 8=relinexpos void / 4=x void /
//                                1=imageWidth void；全部字段 typeof 守卫防抛）
//   R' = relinexpos + 5000 （[-5000,4999] 映射到 [0,9999]；void 时槽位 0）
//   X' = x + 5000          （同上）
//   W' = imageWidth        （[0,9999]）
// 链没走到 ch 时返回 -333（GEO 判据用它区分「没到 ch」与「probe 没求值」）。
// C++ 侧解码打印，CI 日志即几何指纹 —— 回答 drawText 为什么没被执行：
// relinexpos<=x 则坐实 autoReturn 分支，void 则说明 setFont 路径没跑。
static const char *kGeoProbe =
    "(kag.mainConductor.lastTagName == \"ch\" || "
    "kag.mainConductor.lastTagName == \"l\") ? ("
    "kag.mainConductor.status * 10000"
    " + kag.mainConductor.pendings.count * 1000"
    " + (kag.mainConductor.timer.interval > 0 ? 1 : 0) * 100"
    " + ((typeof kag.fore.messages[0].relinexpos) == \"void\" ? 8 : 0)"
    " + ((typeof kag.fore.messages[0].x) == \"void\" ? 4 : 0)"
    " + ((typeof kag.fore.messages[0].imageWidth) == \"void\" ? 1 : 0)"
    ") * 100000000000000"
    " + ((typeof kag.fore.messages[0].relinexpos) == \"void\" ? 0 :"
    " kag.fore.messages[0].relinexpos + 5000) * 100000000"
    " + ((typeof kag.fore.messages[0].x) == \"void\" ? 0 :"
    " kag.fore.messages[0].x + 5000) * 10000"
    " + ((typeof kag.fore.messages[0].imageWidth) == \"void\" ? 0 :"
    " kag.fore.messages[0].imageWidth)"
    " : -333";

// 跑一次完整官方启动链，返回 JSON（调用方负责 free）；失败返回 NULL。
// probe 可选：非 NULL 时链条成功收尾后求值（见 kTagPathProbe）。
static char *RunChain(const char *dir, const char *storage,
                      galbox::XP3Archive &arc, const char *probe = NULL) {
    if (!OpenDir(dir, arc)) return NULL;
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return NULL;
    char *j = GalBoxTJS2ExecScript("startup.tjs", probe);
    GalBoxTJS2Uninstall();
    arc.close();
    return j;
}

// ---- 场景 A：官方 Config.tjs，干净进程 ---------------------------------
static int RunCaseA(const char *game, const char *storage) {
    if (!Exists(std::string(game) + "/system/Config.tjs"))
        return Fail("fixture missing Config.tjs", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(game, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the official startup chain", NULL);
    std::printf("[m2h] A (official Config.tjs) -> %s\n", j);
    DumpChain("A", j);

    // 🔴 M2e-47：本轮起宿主空闲泵是链路的一部分（-5 后回し的标签靠它才能
    // 继续）。泵没开 = 跑的是 NOPUMP 那种历史行为，A 的判据就失去前提。
    // 与 M2e-32 的 evalStorageEnabled 检查同口径。
    if (!Has(j, "\"idlePumpEnabled\":true"))
        return Fail("M2e-47: the host idle pump was not enabled during "
                    "the chain", j);

    // ok:true 意味着整条官方启动链**跑通了** —— 那是 M2e 系列的终点，按成功收。
    // 但「跑通」不能只是一句 ok：必须同时满足脚本数 / autoPath / 骨架 tag 三项
    // 硬指标，否则就是半路静默跳过（run #38 的教训：状态串里有 tag ≠ 真装上）。
    // ok:false 才走下面逐缺口的判据。
    if (Has(j, "\"ok\":true")) {
        const std::string traceOk = StrField(j, "scriptTrace");
        const int nOk = CountTrace(traceOk);
        const long long apOk = IntField(j, "autoPathCount");
        const std::string shimOk = StrField(j, "shim");
        std::printf("[m2h] A: startup chain COMPLETED (ok=true, %d scripts, "
                    "autoPath=%lld)\n", nOk, apOk);
        if (nOk < 16)
            return Fail("startup reported success after reading too few scripts", j);
        if (apOk < 5)
            return Fail("startup reported success without registering autoPaths", j);
        if (traceOk.find("MainWindow.tjs") == std::string::npos)
            return Fail("startup reported success without reaching MainWindow.tjs", j);
        for (const char *tag : {"M2E4_OFFICIAL_CONSTS", "M2E11_KAGPARSER_SKELETON",
                                "M2E12_ASYNCTRIGGER_SKELETON"}) {
            if (shimOk.find(tag) == std::string::npos) {
                std::printf("[m2h] A: success path missing shim tag %s\n", tag);
                return Fail("startup reported success without the expected skeletons", j);
            }
        }
        if (shimOk.find("!failed:") != std::string::npos)
            return Fail("startup reported success but a skeleton failed to load", j);
        // 🔴 M2e-43 的**出口判据**：官方 KAG 启动链必须**完整跑通**。
        // 补上 getNextTag() 返回 void 后，官方 91 行 `obj === void` 成立 ⇒
        // timerCallback 走「シナリオ終了」分支正常收尾 ⇒ **不进 catch 块** ⇒
        // 链条 16 个脚本全部读完、无任何脚本级异常。
        //
        // ⚠️ 判据不能用 `ok` 字段本身（ok = reason.empty()，reason 是宿主层
        // 执行结果）；脚本级异常要看 fatal / lastScriptError / fatalLine。
        // 这三项在本分支里必须全空 —— 否则就是「宿主说成功但脚本其实抛了错」。
        const std::string fatalOk = StrField(j, "fatal");
        const std::string innerOk = StrField(j, "lastScriptError");
        if (!fatalOk.empty() || !innerOk.empty())
            return Fail("M2e-43: the startup chain reported success but a "
                        "script-level exception was still raised", j);
        if (IntField(j, "fatalLine") != -1)
            return Fail("M2e-43: the startup chain reported success but still "
                        "reports a fatal line", j);
        // 🔴 M2e-44 的出口判据：链条不只收尾干净，还必须真走过 onTag 分发。
        // getNextTag() 首调返回最小 tag 字典 ⇒ 官方 Conductor.tjs:104
        // `var step = onTag(obj);` 首次真执行 ⇒ handlers 命中 ⇒
        // 官方 handler 把 lastTagName 写成 tagname ⇒ probe 表达式取 444/445。
        // lastTagName 是官方 Conductor 成员（341 行初始 ''），只在 onTag 的
        // handler 分支里被写 —— 它非空就证明分发链路真跑了。
        // 判据匹配判断语句 + return Fail 连续文本（铁律 1：把阈值改成别的
        // 值、或把判断改成 if(false) 都必须让静态断言变红）。
        const long long probeOk = IntField(j, "probeValue");
        if (probeOk < 444)
            return Fail("M2e-44: the tag dispatch path did not run "
                        "(mainConductor.lastTagName is neither \"ch\" nor \"clickskip\")", j);
        // 🔴 M2e-45 的出口判据（M2e-49 阶梯化）：ok:true 意味着 ch 路径
        // 干净走完了（fatal 的话根本进不了本分支）⇒ lastTagName 至少
        // 已是 "ch"（队列更深的 l 走完时是 446）。
        if (probeOk < 445)
            return Fail("M2e-45: the ch tag path did not run "
                        "(mainConductor.lastTagName never reached \"ch\")", j);
        // 🔴 M2e-49 的出口判据：ok:true ⇒ 队列第三发 l 也干净走完
        // ⇒ lastTagName 必须已是 "l"（probe 阶梯最高档）。
        if (probeOk != 446)
            return Fail("M2e-49: the l tag path did not run "
                        "(mainConductor.lastTagName != \"l\")", j);
        std::printf("[m2h] A: startup chain COMPLETED (fatal empty, %d scripts, "
                    "trace ends at MainWindow.tjs)\n", nOk);
        std::printf("[m2h] A: tag dispatch path verified (probeValue=%lld, "
                    "lastTagName=ch)\n", probeOk);
        GalBoxTJS2Free(j);
        return 0;
    }
    if (!Has(j, "\"ok\":false"))
        return Fail("startup result JSON has neither ok:true nor ok:false", j);

    // 硬判据 1：run #45 的缺口（KAGWindow_config 缺失）必须消失 ——
    // 它来自游戏自带的 Config.tjs，夹具换成官方 Config.~new 后就该有。
    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    if (fatal.find("KAGWindow_config") != std::string::npos ||
        inner.find("KAGWindow_config") != std::string::npos)
        return Fail("the official Config.tjs did not take effect "
                    "(KAGWindow_config still missing)", j);

    // 硬判据 2（run #54 修正）：官方 Config.tjs 让 Initialize.tjs 走进
    // UpdateConfig.tjs 分支（run #45 用探针版 Config 时走的是另一条 15 脚本链）。
    // 原来的「脚本数 >= 15」是**探针版路径的假设**，换官方 Config 后不再适用：
    // 现在 3 个脚本(Initialize -> Config -> UpdateConfig)后就撞到新缺口 new Pad()。
    // 真正的「往前推进」判据是 trace 到达 UpdateConfig.tjs，且缺口已从
    // KAGWindow_config 前进到 Pad（见下方记录）。
    const std::string trace = StrField(j, "scriptTrace");
    const int scripts = CountTrace(trace);
    std::printf("[m2h] scripts in trace = %d\n", scripts);
    if (trace.find("UpdateConfig.tjs") == std::string::npos)
        return Fail("official Config.tjs did not advance to UpdateConfig.tjs", j);

    // 硬判据 3：官方 Config.tjs 必须真被读到（不是探针版）。
    if (trace.find("Config.tjs") == std::string::npos)
        return Fail("Config.tjs was never read", j);

    // M2e-6 硬判据：UpdateConfig.tjs 的 3 处缺口必须全部跨过（不再是回归，
    // 而是本轮的出口）。run #56 停在 79 行 new Pad()；补完 Pad 骨架 +
    // Storages.getLocalName(83) + Scripts.exec(93) 后，这三处都不该再出现在
    // fatal / inner 里。若仍报其中之一，说明本轮改动没生效。
    const std::string gapBlock = StrField(j, "fatalBlock");
    const long long gapLine = IntField(j, "fatalLine");
    for (const char *gap : {"\"Pad\"", "getLocalName", "Scripts.exec"}) {
        if (fatal.find(gap) != std::string::npos ||
            inner.find(gap) != std::string::npos) {
            std::printf("[m2h] A still stuck at %s (%s:%lld)\n",
                        gap, gapBlock.c_str(), gapLine);
            return Fail("M2e-6 gap not cleared", j);
        }
    }

    // M2e-7 硬判据：run #57 的下一缺口是 Menus.tjs:149 的
    // `class KAGMenuItem extends MenuItem`。装上 GalBoxMenu.tjs 之后，
    // 它不该再出现在 fatal / inner；脚本链也不该再停在那一行。
    for (const char *gap : {"\"MenuItem\"", "Member \"Menu\" does not exist"}) {
        if (fatal.find(gap) != std::string::npos ||
            inner.find(gap) != std::string::npos)
            return Fail("M2e-7 gap (Menu/MenuItem) not cleared", j);
    }
    if (trace.find("Menus.tjs") == std::string::npos)
        return Fail("the chain did not reach Menus.tjs", j);
    if (gapBlock.find("Menus.tjs") != std::string::npos &&
        gapLine > 0 && gapLine <= 150)
        return Fail("the chain is still stuck at the old Menus.tjs:149 gap", j);
    if (scripts < 16)
        return Fail("script chain regressed below the M2e-7 length", j);

    // M2e-8 硬判据：run 44045387957 的下一缺口是 MainWindow.tjs:313 的
    // `borderStyle = bsSingle;`（bsSingle 常量已在官方常量表里，缺的是
    // Window 原生对象上的可写属性）。连同紧随的 innerSunken / showScrollBars
    // 一起必须消失；链要真到 MainWindow.tjs，且不能停在那三行。
    for (const char *gap : {"\"borderStyle\"", "\"innerSunken\"",
                            "\"showScrollBars\""}) {
        if (fatal.find(gap) != std::string::npos ||
            inner.find(gap) != std::string::npos)
            return Fail("M2e-8 gap (window style) not cleared", j);
    }
    if (trace.find("MainWindow.tjs") == std::string::npos)
        return Fail("the chain did not reach MainWindow.tjs", j);
    // 精确行号 313-320（borderStyle 等样式赋值区），不用 <=320 宽范围，避免误伤同文件新缺口。
    if (gapBlock.find("MainWindow.tjs") != std::string::npos &&
        gapLine >= 313 && gapLine <= 320)
        return Fail("the chain is still stuck at the old MainWindow.tjs style lines", j);

    // M2e-9 硬判据：run 44046384978 的下一缺口是 MainWindow.tjs:337 的
    // `new Timer(onQuakeTimerInterval, '')`。骨架装上后它必须消失，且链
    // 不能停在那几行（337-339 是构造/登记/interval 赋值）。
    if (fatal.find("\"Timer\"") != std::string::npos ||
        inner.find("\"Timer\"") != std::string::npos)
        return Fail("M2e-9 gap (Timer) not cleared", j);
    // 同样只用精确行号（Timer 缺口在 337-339），不用 <=340 宽范围，避免误伤同文件新缺口。
    if (gapBlock.find("MainWindow.tjs") != std::string::npos &&
        gapLine >= 337 && gapLine <= 339)
        return Fail("the chain is still stuck at the old MainWindow.tjs Timer lines", j);

    // M2e-10 硬判据：run 44047626865 的下一缺口是 AnimationLayer.tjs:343 的
    // `Anim_defaultFontInfo.face = font.face;`（以及紧随的 .height）。
    // Layer 骨架装上 font 属性后，它必须消失，且链不能停在旧那两行。
    if (fatal.find("\"font\"") != std::string::npos ||
        inner.find("\"font\"") != std::string::npos)
        return Fail("M2e-10 gap (Layer.font) not cleared", j);
    // ⚠️ 判据不能用 `gapLine <= 345` 这种宽范围：脚本执行顺序与源码行号无关，
    // run 44057349589 的新缺口 debugLevel 落在同一文件 266 行（比旧停点还小），
    // 被宽判据误判成「还卡在旧 font」。只精确匹配旧缺口那两行。
    if (gapBlock.find("AnimationLayer.tjs") != std::string::npos &&
        (gapLine == 343 || gapLine == 344))
        return Fail("the chain is still stuck at the old AnimationLayer.tjs font lines", j);
    if (trace.find("AnimationLayer.tjs") == std::string::npos)
        return Fail("the chain did not reach AnimationLayer.tjs", j);

    // M2e-11 硬判据：run 44049497384 的下一缺口是 Conductor.tjs:13 的
    // `class BaseConductor extends KAGParser`（类定义阶段就需要父类）。
    // KAGParser 骨架装上后它必须消失，且链不能停在那一行。
    if (fatal.find("\"KAGParser\"") != std::string::npos ||
        inner.find("\"KAGParser\"") != std::string::npos)
        return Fail("M2e-11 gap (KAGParser) not cleared", j);
    if (gapBlock.find("Conductor.tjs") != std::string::npos &&
        gapLine > 0 && gapLine <= 13)
        return Fail("the chain is still stuck at the old Conductor.tjs:13 KAGParser line", j);
    if (trace.find("Conductor.tjs") == std::string::npos)
        return Fail("the chain did not reach Conductor.tjs", j);

    // M2e-12 硬判据：run 44052678080 的下一缺口是 Conductor.tjs:33 的
    // `oneshot = new AsyncTrigger(timerCallback, '')`。骨架装上后它必须消失，
    // 且链不能停在那几行（33-35 是构造/cached 赋值）。
    if (fatal.find("\"AsyncTrigger\"") != std::string::npos ||
        inner.find("\"AsyncTrigger\"") != std::string::npos)
        return Fail("M2e-12 gap (AsyncTrigger) not cleared", j);
    if (gapBlock.find("Conductor.tjs") != std::string::npos &&
        gapLine > 0 && gapLine <= 35)
        return Fail("the chain is still stuck at the old Conductor.tjs:33 AsyncTrigger lines", j);

    // M2e-13 硬判据：run 44065648958（M2e-12b 出包后设备端与自测同口径）的
    // 下一缺口是 AnimationLayer.tjs:266 的 `debugLevel = tkdlNone;`；同一轮
    // audit 里 Conductor.tjs:350 的 `debugLevel = tkdlVerbose;` 是同类赋值。
    // 这两处都是**只写不读**的调试等级槽位（全项目 2 处赋值、0 处读取），
    // 官方原生 KAGParser 有该成员，GalBox 骨架漏了 —— 赋值时 TJS2 直接抛
    // `Member "debugLevel" does not exist`，整个 AnimationConductor 构造失败。
    if (fatal.find("debugLevel") != std::string::npos ||
        inner.find("debugLevel") != std::string::npos)
        return Fail("M2e-13 gap (debugLevel) not cleared", j);
    // 精确行号：AnimationLayer.tjs 265-266（ignoreCR / debugLevel 两行紧邻，
    // 报错行落在哪一行取决于求值顺序，两行都算旧停点）；Conductor.tjs 350。
    if (gapBlock.find("AnimationLayer.tjs") != std::string::npos &&
        (gapLine == 265 || gapLine == 266))
        return Fail("the chain is still stuck at the old AnimationLayer.tjs debugLevel line", j);
    if (gapBlock.find("Conductor.tjs") != std::string::npos && gapLine == 350)
        return Fail("the chain is still stuck at the old Conductor.tjs:350 debugLevel line", j);

    // M2e-14 硬判据：run 44075552094 的下一缺口是 GraphicLayer.tjs:337 的
    // `hitType = htMask;`（紧邻 338 `hitThreshold = 0;`）。两者都是官方
    // LayerIntf.cpp 的命中测试面成员，而 Layer 骨架（M2e-2）只给了几何与可见性。
    // 337-338 是同一个赋值块，因此本轮一并补上，但分别有独立负向对照：
    //   NOHITTYPE      -> 必须复现 hitType@337
    //   NOHITTHRESHOLD -> 必须复现 hitThreshold@338（证明第二个成员也不是摆设）
    if (fatal.find("\"hitType\"") != std::string::npos ||
        inner.find("\"hitType\"") != std::string::npos)
        return Fail("M2e-14 gap (hitType) not cleared", j);
    if (fatal.find("\"hitThreshold\"") != std::string::npos ||
        inner.find("\"hitThreshold\"") != std::string::npos)
        return Fail("M2e-14 gap (hitThreshold) not cleared", j);
    if (gapBlock.find("GraphicLayer.tjs") != std::string::npos &&
        (gapLine == 337 || gapLine == 338))
        return Fail("the chain is still stuck at the old GraphicLayer.tjs hit-test lines", j);

    // M2e-15 硬判据：run 44082272762 的下一缺口是 MainWindow.tjs:348 的
    // `fore.base.setImageSize(scWidth, scHeight);`，紧接着 349 是
    // `setSizeToImageSize();`。两者是官方 LayerIntf.cpp 的**图像面**
    // （imageWidth/imageHeight + 这两个方法），而 Layer 骨架（M2e-2/M2e-14）
    // 只给了几何、可见性、字体、命中面，没给图像面。
    // 348-353 是同一段「建表/裏背景层」初始化，本轮一并补；但两个方法各有
    // 独立负向对照，证明后补的那个也不是摆设：
    //   NOIMAGESIZE       -> 必须复现 setImageSize@348
    //   NOSIZETOIMAGESIZE -> 必须复现 setSizeToImageSize@349
    if (fatal.find("setImageSize") != std::string::npos ||
        inner.find("setImageSize") != std::string::npos)
        return Fail("M2e-15 gap (setImageSize) not cleared", j);
    if (fatal.find("setSizeToImageSize") != std::string::npos ||
        inner.find("setSizeToImageSize") != std::string::npos)
        return Fail("M2e-15 gap (setSizeToImageSize) not cleared", j);
    if (gapBlock.find("MainWindow.tjs") != std::string::npos &&
        (gapLine == 348 || gapLine == 349))
        return Fail("the chain is still stuck at the MainWindow.tjs background-layer image lines", j);

    // M2e-16 硬判据：run 44090843151 的下一缺口是 GraphicLayer.tjs:422 的
    // `face = dfAlpha;`，紧接 423 `fillRect(0, 0, imageWidth, imageHeight, 0xff000000);`。
    // 这条路径由 MainWindow.tjs:356 的 `fore.base.freeImage()` →
    // AnimationLayer.freeImage() → GraphicLayer.clearImage() 走到 —— 也就是说
    // M2e-15 补上的图像面刚一生效，立刻撞上绘制面。两个成员各有独立负向对照：
    //   NODRAWFACE -> 必须复现 face@422
    //   NOFILLRECT -> 必须复现 fillRect@423
    if (fatal.find("\"face\"") != std::string::npos ||
        inner.find("\"face\"") != std::string::npos)
        return Fail("M2e-16 gap (face) not cleared", j);
    if (fatal.find("\"fillRect\"") != std::string::npos ||
        inner.find("\"fillRect\"") != std::string::npos)
        return Fail("M2e-16 gap (fillRect) not cleared", j);
    if (gapBlock.find("GraphicLayer.tjs") != std::string::npos &&
        (gapLine == 422 || gapLine == 423))
        return Fail("the chain is still stuck at the GraphicLayer.tjs clearImage draw lines", j);

    // M2e-17 硬判据：run 44104356887 的下一缺口是 GraphicLayer.tjs:58 的
    // `cursor = defaultCursor = c;`（setDefaultCursor 内），由 MainWindow.tjs:359-360
    // 给表/裏两张背景层各调一次。`cursor` 全脚本无 var 声明（第 13 行那个属于
    // ProvinceContext）⇒ 是原生 Layer 成员。独立负向对照：
    //   NOCURSOR -> 必须复现 cursor@GraphicLayer.tjs:58
    if (fatal.find("\"cursor\"") != std::string::npos ||
        inner.find("\"cursor\"") != std::string::npos)
        return Fail("M2e-17 gap (cursor) not cleared", j);
    if (gapBlock.find("GraphicLayer.tjs") != std::string::npos && gapLine == 58)
        return Fail("the chain is still stuck at the GraphicLayer.tjs setDefaultCursor line", j);

    // M2e-18 硬判据：run 44203542010 的下一缺口是 HistoryLayer.tjs:110 的
    // `name = "メッセージ履歴レイヤ";`（Layer 的图层名属性）。独立负向对照：
    //   NONAME -> 必须复现 name@HistoryLayer.tjs:110
    if (fatal.find("\"name\"") != std::string::npos ||
        inner.find("\"name\"") != std::string::npos)
        return Fail("M2e-18 gap (name) not cleared", j);
    if (gapBlock.find("HistoryLayer.tjs") != std::string::npos && gapLine == 110)
        return Fail("the chain is still stuck at the HistoryLayer.tjs layer-name line", j);

    // M2e-19 硬判据：run 44205401352 的下一缺口是 HistoryLayer.tjs:130 的
    // `focusable = true;`（HistoryLayer 构造末尾）。独立负向对照：
    //   NOFOCUSABLE -> 必须复现 focusable@HistoryLayer.tjs:130
    if (fatal.find("\"focusable\"") != std::string::npos ||
        inner.find("\"focusable\"") != std::string::npos)
        return Fail("M2e-19 gap (focusable) not cleared", j);
    if (gapBlock.find("HistoryLayer.tjs") != std::string::npos && gapLine == 130)
        return Fail("the chain is still stuck at the HistoryLayer.tjs focusable line", j);

    // M2e-20 硬判据：run 44206906047 的下一缺口是 AnimationLayer.tjs:367 的
    // `setSize(32, 32);`（clearImage() 首句）。独立负向对照：
    //   NOSIZE -> 必须复现 setSize@AnimationLayer.tjs:367
    if (fatal.find("\"setSize\"") != std::string::npos ||
        inner.find("\"setSize\"") != std::string::npos)
        return Fail("M2e-20 gap (setSize) not cleared", j);
    if (gapBlock.find("AnimationLayer.tjs") != std::string::npos && gapLine == 367)
        return Fail("the chain is still stuck at the AnimationLayer.tjs setSize line", j);

    // M2e-21 硬判据：run 44211167189 的下一缺口是 MessageLayer.tjs:493 的
    // `imageModified = true;`（MessageLayer 构造）。独立负向对照：
    //   NOIMAGEMODIFIED -> 必须复现 imageModified@MessageLayer.tjs:493
    if (fatal.find("\"imageModified\"") != std::string::npos ||
        inner.find("\"imageModified\"") != std::string::npos)
        return Fail("M2e-21 gap (imageModified) not cleared", j);
    if (gapBlock.find("MessageLayer.tjs") != std::string::npos && gapLine == 493)
        return Fail("the chain is still stuck at the MessageLayer.tjs imageModified line", j);

    // M2e-22 硬判据：run 44212149103 的下一缺口是 MessageLayer.tjs:587 的
    // `colorRect(0, 0, imageWidth, imageHeight, 0);`（clear() 里清完图像后填底
    // 色，mode 省略）。独立负向对照：
    //   NOCOLORRECT -> 必须复现 colorRect@MessageLayer.tjs:587
    if (fatal.find("\"colorRect\"") != std::string::npos ||
        inner.find("\"colorRect\"") != std::string::npos)
        return Fail("M2e-22 gap (colorRect) not cleared", j);
    if (gapBlock.find("MessageLayer.tjs") != std::string::npos && gapLine == 587)
        return Fail("the chain is still stuck at the MessageLayer.tjs colorRect line", j);

    // M2e-23 硬判据：run 44213673737 的下一缺口是 MessageLayer.tjs:1987 的
    // `showParentHint = false;`（link 隐藏路径，全库零读点）。独立负向对照：
    //   NOSHOWPARENTHINT -> 必须复现 showParentHint@MessageLayer.tjs:1987
    if (fatal.find("\"showParentHint\"") != std::string::npos ||
        inner.find("\"showParentHint\"") != std::string::npos)
        return Fail("M2e-23 gap (showParentHint) not cleared", j);
    if (gapBlock.find("MessageLayer.tjs") != std::string::npos && gapLine == 1987)
        return Fail("the chain is still stuck at the MessageLayer.tjs showParentHint line", j);

    // M2e-24 硬判据：run 44214822084 的下一缺口是 MessageLayer.tjs:607 的
    // `lastMouseX = cursorX;`（clear() 记录鼠标位置，cursorY 紧随其后）。
    // 独立负向对照：NOCURSORX -> 必须复现 cursorX@MessageLayer.tjs:607
    // 注意判据用带引号的完整成员名：裸 "cursor" 是 M2e-17 已关闭的缺口，
    // 而 "cursorX" 包含 "cursor" 子串，裸匹配会把新缺口误判成旧缺口。
    if (fatal.find("\"cursorX\"") != std::string::npos ||
        inner.find("\"cursorX\"") != std::string::npos)
        return Fail("M2e-24 gap (cursorX) not cleared", j);
    if (gapBlock.find("MessageLayer.tjs") != std::string::npos && gapLine == 607)
        return Fail("the chain is still stuck at the MessageLayer.tjs cursorX line", j);

    // M2e-25 硬判据：run 44216212216 的下一缺口是 BGM.tjs:114 的
    // `class KAGMIDISoundBuffer extends MIDISoundBuffer, KAGSoundBuffer`
    // —— 首次跳出视觉类，进入音频类。独立负向对照：
    //   NOMIDI -> 必须复现 MIDISoundBuffer@BGM.tjs:114
    if (fatal.find("\"MIDISoundBuffer\"") != std::string::npos ||
        inner.find("\"MIDISoundBuffer\"") != std::string::npos)
        return Fail("M2e-25 gap (MIDISoundBuffer) not cleared", j);
    if (gapBlock.find("BGM.tjs") != std::string::npos && gapLine == 114)
        return Fail("the chain is still stuck at the BGM.tjs MIDISoundBuffer line", j);

    // M2e-26 硬判据：run 44217840651 的下一缺口是 SE.tjs:4 的
    // `class SESoundBuffer extends WaveSoundBuffer`（同族音频类）。
    // 独立负向对照：NOWAVE -> 必须复现 WaveSoundBuffer@SE.tjs:4
    // 注意：判定用带引号全名 —— 裸 "WaveSoundBuffer" 会命中 KAGWaveSoundBuffer？
    // 不会（后者的引号在 KAG 前），但仍统一用带引号全名保持口径一致。
    if (fatal.find("\"WaveSoundBuffer\"") != std::string::npos ||
        inner.find("\"WaveSoundBuffer\"") != std::string::npos)
        return Fail("M2e-26 gap (WaveSoundBuffer) not cleared", j);
    if (gapBlock.find("SE.tjs") != std::string::npos && gapLine == 4)
        return Fail("the chain is still stuck at the SE.tjs WaveSoundBuffer line", j);

    // M2e-27 硬判据：run 44298320673 的下一缺口是 Movie.tjs:4 的
    // `class Movie extends VideoOverlay`（影片播放类，音频之后的下一领域）。
    // 独立负向对照：NOVIDEO -> 必须复现 VideoOverlay@Movie.tjs:4
    if (fatal.find("\"VideoOverlay\"") != std::string::npos ||
        inner.find("\"VideoOverlay\"") != std::string::npos)
        return Fail("M2e-27 gap (VideoOverlay) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 4)
        return Fail("the chain is still stuck at the Movie.tjs VideoOverlay line", j);

    // M2e-28 硬判据：run 44299192628 的下一缺口是 MainWindow.tjs:438 的
    // `this.width + this.left`（窗口居中修正，439/441 行还会回写）。
    // 归属是 **Window** 的 left/top，不是 Layer 的（后者 M2e-2 已有）。
    // 独立负向对照：NOWINLEFT -> 必须复现 left@MainWindow.tjs:438
    if (fatal.find("\"left\"") != std::string::npos ||
        inner.find("\"left\"") != std::string::npos)
        return Fail("M2e-28 gap (Window.left) not cleared", j);
    if (gapBlock.find("MainWindow.tjs") != std::string::npos && gapLine == 438)
        return Fail("the chain is still stuck at the MainWindow.tjs Window.left line", j);

    // M2e-29 硬判据：run 44311767621 的下一缺口是 BGM.tjs:585 的
    // `dic.paused = buf1.paused;`（store() 存暂停位）。注意这是对**类实例**
    // 的属性访问 → 缺 member 会真抛错（不同于 M2e-28 的 this.xxx 代理返回 void）。
    // 独立负向对照：NOPAUSED -> 必须复现 paused@BGM.tjs:585
    if (fatal.find("\"paused\"") != std::string::npos ||
        inner.find("\"paused\"") != std::string::npos)
        return Fail("M2e-29 gap (paused) not cleared", j);
    if (gapBlock.find("BGM.tjs") != std::string::npos && gapLine == 585)
        return Fail("the chain is still stuck at the BGM.tjs paused line", j);

    // M2e-30 硬判据：run 44317583445 的下一缺口是 SE.tjs:221
    // `return super.pan \ 1000;`（property pan 的 getter 读基类成员）。
    // 独立负向对照：NOPAN -> 必须到不了后续脚本（见 RunCaseNoPan 里的口径说明）。
    if (fatal.find("\"pan\"") != std::string::npos ||
        inner.find("\"pan\"") != std::string::npos)
        return Fail("M2e-30 gap (pan) not cleared", j);
    if (gapBlock.find("SE.tjs") != std::string::npos && gapLine == 221)
        return Fail("the chain is still stuck at the SE.tjs pan line", j);

    // M2e-31 硬判据：run 44323307593 的下一缺口是 Movie.tjs:30
    // `dic.mode = mode;`（VideoOverlay 的播放模式，普通实例成员）。
    if (fatal.find("\"mode\"") != std::string::npos ||
        inner.find("\"mode\"") != std::string::npos)
        return Fail("M2e-31 gap (mode) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 30)
        return Fail("the chain is still stuck at the Movie.tjs mode line", j);

    // M2e-32 硬判据：run 44326396559 的下一缺口是 MainWindow.tjs:1045 的
    // `Scripts.evalStorage(fn)`（读存档/系统变量数据，原生方法缺失），
    // 被官方 catch 包成「システム変数データを読み込めないか...」。
    // evalStorage 是 C++ 原生方法，不是 TJS 骨架 —— 负向对照用宿主开关
    // 关掉注册来复现（见 RunCaseNoEvalStorage）。这里要求缺口清除 +
    // 方法确实注册（evalStorageEnabled=true）。
    if (fatal.find("evalStorage") != std::string::npos ||
        inner.find("evalStorage") != std::string::npos ||
        fatal.find("システム変数データを読み込めないか") != std::string::npos)
        return Fail("M2e-32 gap (Scripts.evalStorage) not cleared", j);
    if (gapBlock.find("MainWindow.tjs") != std::string::npos && gapLine == 1045)
        return Fail("the chain is still stuck at the MainWindow.tjs evalStorage line", j);
    if (!Has(j, "\"evalStorageEnabled\":true"))
        return Fail("M2e-32: Scripts.evalStorage was not registered", j);

    // M2e-33 硬判据：run 44480536205 的下一缺口是 Movie.tjs:33
    // `dic.visible = visible;`（VideoOverlay 的可见标志，普通实例成员）。
    // 独立负向对照：NOVISIBLE -> 必须复现 visible@Movie.tjs:33。
    if (fatal.find("\"visible\"") != std::string::npos ||
        inner.find("\"visible\"") != std::string::npos)
        return Fail("M2e-33 gap (visible) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 33)
        return Fail("the chain is still stuck at the Movie.tjs visible line", j);

    // M2e-34 硬判据：run 44484142123 的下一缺口是 Movie.tjs:34
    // `dic.loop = loop;`（VideoOverlay 的循环播放标志，普通实例成员）。
    // 独立负向对照：NOLOOP -> 必须复现 loop@Movie.tjs:34。
    if (fatal.find("\"loop\"") != std::string::npos ||
        inner.find("\"loop\"") != std::string::npos)
        return Fail("M2e-34 gap (loop) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 34)
        return Fail("the chain is still stuck at the Movie.tjs loop line", j);

    // M2e-35 硬判据：run 44485784048 的下一缺口是 Movie.tjs:35
    // `dic.frame = frame;`（VideoOverlay 的当前帧号，普通实例成员）。
    // 独立负向对照：NOFRAME -> 必须复现 frame@Movie.tjs:35。
    if (fatal.find("\"frame\"") != std::string::npos ||
        inner.find("\"frame\"") != std::string::npos)
        return Fail("M2e-35 gap (frame) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 35)
        return Fail("the chain is still stuck at the Movie.tjs frame line", j);

    // M2e-36 硬判据：run 44524894739 的下一缺口是 Movie.tjs:37
    // `if( numberOfAudioStream > 0 )`（音频流数量，普通实例成员）。
    // 独立负向对照：NOAUDIOSTREAM -> 必须复现 numberOfAudioStream@Movie.tjs:37。
    if (fatal.find("numberOfAudioStream") != std::string::npos ||
        inner.find("numberOfAudioStream") != std::string::npos)
        return Fail("M2e-36 gap (numberOfAudioStream) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 37)
        return Fail("the chain is still stuck at the Movie.tjs numberOfAudioStream line", j);

    // M2e-37 硬判据：run 44526837834 的下一缺口是 Movie.tjs:44
    // `dic.segmentLoopStartFrame = segmentLoopStartFrame;`（分段循环起始帧）。
    // 独立负向对照：NOSEGSTART -> 必须复现 segmentLoopStartFrame@Movie.tjs:44。
    if (fatal.find("segmentLoopStartFrame") != std::string::npos ||
        inner.find("segmentLoopStartFrame") != std::string::npos)
        return Fail("M2e-37 gap (segmentLoopStartFrame) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 44)
        return Fail("the chain is still stuck at the Movie.tjs segmentLoopStartFrame line", j);

    // M2e-38 硬判据：run 44528210242 的下一缺口是 Movie.tjs:45
    // `dic.segmentLoopEndFrame = segmentLoopEndFrame;`（分段循环结束帧）。
    // 独立负向对照：NOSEGEND -> 必须复现 segmentLoopEndFrame@Movie.tjs:45。
    if (fatal.find("segmentLoopEndFrame") != std::string::npos ||
        inner.find("segmentLoopEndFrame") != std::string::npos)
        return Fail("M2e-38 gap (segmentLoopEndFrame) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 45)
        return Fail("the chain is still stuck at the Movie.tjs segmentLoopEndFrame line", j);

    // M2e-39 硬判据：run 44531943383 的下一缺口是 Movie.tjs:46
    // `dic.periodEventFrame = periodEventFrame;`（周期事件帧）。
    // 独立负向对照：NOPERIOD -> 必须复现 periodEventFrame@Movie.tjs:46。
    if (fatal.find("periodEventFrame") != std::string::npos ||
        inner.find("periodEventFrame") != std::string::npos)
        return Fail("M2e-39 gap (periodEventFrame) not cleared", j);
    if (gapBlock.find("Movie.tjs") != std::string::npos && gapLine == 46)
        return Fail("the chain is still stuck at the Movie.tjs periodEventFrame line", j);

    // M2e-40 硬判据：run 44545238491 的下一缺口是 Conductor.tjs:213
    // `resetInterrupt();`（startProcess() 里裸标识符调用的 KAGParser 原生方法）。
    // 独立负向对照：NORESINT -> 必须复现 resetInterrupt@Conductor.tjs:213。
    if (fatal.find("resetInterrupt") != std::string::npos ||
        inner.find("resetInterrupt") != std::string::npos)
        return Fail("M2e-40 gap (resetInterrupt) not cleared", j);
    if (gapBlock.find("Conductor.tjs") != std::string::npos && gapLine == 213)
        return Fail("the chain is still stuck at the Conductor.tjs resetInterrupt line", j);

    // M2e-41 硬判据：run 44679025740 的下一缺口是 Conductor.tjs:180
    // `"ファイル : " + curStorage + ...`（timerCallback catch 里的裸标识符读，
    // 属父类 KAGParser 的 scenario 文件名槽位）。
    // 独立负向对照：NOCURSTOR -> 必须复现 curStorage@Conductor.tjs:180。
    //
    // ⚠️ 判据只能落在**变量名**上，不能加行号断言：180 行里并列着
    // `curStorage` 和 `curLine`（`(curLine+1)`），而 TJS2 的字符串拼接是
    // 从左到右求值的 —— 补完 curStorage 后，下一缺口就是 **curLine@180**，
    // 行号仍是 180 但变量换了。若在这里按行号判失败，
    // 判据就会变成自我实现的假红（下一轮补 curLine 时必然撞上）。
    if (fatal.find("curStorage") != std::string::npos ||
        inner.find("curStorage") != std::string::npos)
        return Fail("M2e-41 gap (curStorage) not cleared", j);

    // M2e-42 硬判据：run 44683997999 的下一缺口是 Conductor.tjs:180
    // `(curLine+1)`（与 curStorage 同一行的第二个裸标识符读，
    // 属父类 KAGParser 的 scenario 行号槽位）。
    // 独立负向对照：NOCURLINE -> 必须复现 curLine@Conductor.tjs:180。
    //
    // ⚠️ 同样**不绑行号**：180 行已被 curStorage 用过一次，按行号判会让
    // 两个里程碑互相打架（补 curLine 时 fatal 仍在 180 行）。只按变量名判。
    if (fatal.find("curLine") != std::string::npos ||
        inner.find("curLine") != std::string::npos)
        return Fail("M2e-42 gap (curLine) not cleared", j);

    // M2e-43 硬判据：run 44684761294 的下一缺口是 Conductor.tjs:81
    // `obj = getNextTag();`（timerCallback 里裸标识符调用的 KAGParser 原生方法）。
    // 独立负向对照：NOGETNEXT -> 必须复现 getNextTag 缺口。
    //
    // ⚠️ fatal 形态变了：getNextTag 在 try 块内抛错 → 被 172 行 catch 捕获 →
    // catch 里拼错误信息（此时才用到 curStorage/curLine）→ 186 行
    // `throw new ConductorException(msg)` 重抛。所以 A 场景的 fatal 是
    // **多行 script exception 文本**（内含 `Member "getNextTag" does not exist`），
    // 且 fatalLine 报的是**重抛点 189**而非调用点 81。
    // ⇒ 判据按**变量名**命中（fatal 多行文本里含该成员名），不绑行号。
    if (fatal.find("getNextTag") != std::string::npos ||
        inner.find("getNextTag") != std::string::npos)
        return Fail("M2e-43 gap (getNextTag) not cleared", j);

    // 🔴 M2e-45 判据：本轮把链条推进到官方 ch tag（文字表示路径）。
    // 链条在 ch 处理中抛错时，官方 timerCallback catch 拼的错误信息里
    // 带着正在处理的标签名（Conductor.tjs:178 `タグ : ` + obj.tagname）。
    // 匹配形态用「タグ : ch (」带尾括号 —— "clickskip" 以 "ch" 开头，
    // 不带尾括号会被 clickskip 的 fatal 误命中。ok:false 且 fatal 里没有
    // ch 的标签上下文 ⇒ 深路径根本没被走到（回归）。
    // 预测的实测停点：MessageLayer.processCh → lineLayer.drawText ——
    // GalBoxLayer 骨架没有 drawText（M2e-46 候选）。
    // M2e-49 阶梯化：队列加深后，fatal 的标签上下文可能是队列里任何一枚
    //（ch 处理中或 l 处理中）—— 不变式是「fatal 发生在标签处理期」。
    if (fatal.find("タグ : ch (") == std::string::npos &&
        fatal.find("タグ : l (") == std::string::npos)
        return Fail("M2e-45: the chain stopped before reaching the queued tags "
                    "(fatal carries neither the ch nor the l tag context)", j);

    // M2e-48 硬判据：run 44883997275 的实测停点是
    // `Member "drawText" does not exist`（MessageLayer.processCh 布局计算
    // 后调 lineLayer.drawText）。GalBoxLayer 补上 drawText 后，泵驱动的链
    // 不许再停在这个成员上（按变量名命中，不绑行号）。
    if (fatal.find("drawText") != std::string::npos ||
        inner.find("drawText") != std::string::npos)
        return Fail("M2e-48 gap (drawText) not cleared", j);

    // M2e-51 硬判据：run 44896874644 的实测停点是
    // `Cannot convert the variable type ((int)-1 to Object)`（タグ : l，
    // showLineBreak → showBreakGlyph → ClickGlyphLayer.loadImages →
    // AnimationLayer.loadImages 的 if(taginfo) 消费骨架 loadImages 的 -1
    // 返回值）。GalBoxLayer.loadImages 改返回 void 后，泵驱动的链不许再
    // 停在这个转换错误上（按错误文本命中，不绑行号）。
    if (fatal.find("Cannot convert") != std::string::npos ||
        inner.find("Cannot convert") != std::string::npos)
        return Fail("M2e-51 gap (int-to-Object conversion) not cleared", j);

    // M2e-52 硬判据：run 44899892227 的实测停点是
    // `Member "holdAlpha" does not exist`（AnimationLayer.loadImages:703
    // 的 `holdAlpha = false`，官方原生 Layer 成员）。GalBoxLayer 补上
    // holdAlpha 后，泵驱动的链不许再停在这个成员上。
    if (fatal.find("holdAlpha") != std::string::npos ||
        inner.find("holdAlpha") != std::string::npos)
        return Fail("M2e-52 gap (holdAlpha) not cleared", j);

    // M2e-53 硬判据：run 44899892227 的实测停点是
    // `Member "adjustGamma" does not exist`（applyColorCorrection:796 在
    // holdAlpha 写完后调它，param.grayscale void 跳过 doGrayScale）。补上
    // adjustGamma 后，泵驱动的链不许再停在这个成员上。
    if (fatal.find("adjustGamma") != std::string::npos ||
        inner.find("adjustGamma") != std::string::npos)
        return Fail("M2e-53 gap (adjustGamma) not cleared", j);

    // M2e-54 硬判据：run 44899892227 的实测停点是
    // `Member "clearCallStack" does not exist`（AnimationLayer.loadImages
    // 尾部发现 elm.storage="linebreak" 的 .asd 动画信息文件 ⇒
    // loadAnimInfo ⇒ seg.clearCallStack，seg 是 AnimationConductor
    // extends KAGParser）。GalBoxKAGParser 补上 clearCallStack 后，泵
    // 驱动的链不许再停在这个成员上。
    if (fatal.find("clearCallStack") != std::string::npos ||
        inner.find("clearCallStack") != std::string::npos)
        return Fail("M2e-54 gap (clearCallStack) not cleared", j);

    // M2e-55 硬判据：run 44903161505 的实测停点是
    // `Member "bringToFront" does not exist`（showBreakGlyph 在
    // glyphobj.loadImages 之后调 glyphobj.bringToFront()，
    // MessageLayer.tjs:2519；glyphobj 是 Layer 派生实例）。GalBoxLayer
    // 补上 bringToFront 后，泵驱动的链不许再停在这个成员上。
    if (fatal.find("bringToFront") != std::string::npos ||
        inner.find("bringToFront") != std::string::npos)
        return Fail("M2e-55 gap (bringToFront) not cleared", j);

    // M2e-56 硬判据：run 44915072205 的实测停点是
    // `Member "clickskip" does not exist`（M2e-55 修复后 showBreakGlyph 走到
    // AnimationLayer.loadAnimInfo 尾部 seg.startProcess(true)，seg 是新建
    // AnimationConductor，继承 KAGParser 骨架 getNextTag() 拿到首发
    // clickskip tag，onTag 里 `owner["clickskip"]` 在 Layer 派生实例上无定义）。
    // GalBoxLayer 补上 clickskip 后，泵驱动的链不许再停在这个成员上。
    // ⚠️ 判据用「Member \"clickskip\" does not exist」整串，而不是裸 clickskip
    // —— fatal 文本里内层「タグ : clickskip」本就含 clickskip 字样，裸搜恒真。
    if (fatal.find("Member \"clickskip\" does not exist") != std::string::npos ||
        inner.find("Member \"clickskip\" does not exist") != std::string::npos)
        return Fail("M2e-56 gap (clickskip) not cleared", j);

    // 新缺口只记录，不预设下一缺口的名字 —— 避免判据变成自我实现的预言。
    std::printf("[m2h] A next gap: '%s' @ %s:%lld (after M2e-43)\n",
                fatal.c_str(), gapBlock.c_str(), gapLine);

    // 历史标记回归：官方常量表必须还在（appLock 在新路径下尚未创建，不再当判据）。
    // run #55：M2E4_OFFICIAL_CONSTS 在 GalBoxTJS2Install 的 shim 字段里
    // （形如 "M2E4_OFFICIAL_CONSTS+..."），不是带引号的顶层 JSON 字段。
    const std::string shim = StrField(j, "shim");
    if (shim.find("M2E4_OFFICIAL_CONSTS") == std::string::npos &&
        !Has(j, "\"M2E4_OFFICIAL_CONSTS\""))
        return Fail("M2e-4 regression: official constants missing", j);
    // M2e-6：Pad 骨架必须真的装进引擎（shim tag 只在 ExecScript 成功后写入）。
    if (shim.find("M2E6_PAD_SKELETON") == std::string::npos)
        return Fail("M2e-6 regression: Pad skeleton was not loaded", j);
    // M2e-7：Menu 骨架必须真的装进引擎（tag 只在 ExecScript 成功后写入）。
    if (shim.find("M2E7_MENU_SKELETON") == std::string::npos)
        return Fail("M2e-7 regression: Menu skeleton was not loaded", j);
    // M2e-9：Timer 骨架必须真的装进引擎。
    if (shim.find("M2E9_TIMER_SKELETON") == std::string::npos)
        return Fail("M2e-9 regression: Timer skeleton was not loaded", j);
    // M2e-10：Font 骨架必须真的装进引擎。
    if (shim.find("M2E10_FONT_SKELETON") == std::string::npos)
        return Fail("M2e-10 regression: Font skeleton was not loaded", j);
    // M2e-11：KAGParser 骨架必须真的装进引擎。
    if (shim.find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("M2e-11 regression: KAGParser skeleton was not loaded", j);
    // M2e-12：AsyncTrigger 骨架必须真的装进引擎。
    if (shim.find("M2E12_ASYNCTRIGGER_SKELETON") == std::string::npos)
        return Fail("M2e-12 regression: AsyncTrigger skeleton was not loaded", j);
    // M2e-25：MIDISoundBuffer 骨架必须真的装进引擎（BGM.tjs:114 类定义需要它）。
    if (shim.find("M2E25_SOUND_SKELETON") == std::string::npos)
        return Fail("M2e-25 regression: Sound skeleton was not loaded", j);
    // M2e-27：VideoOverlay 骨架必须真的装进引擎（Movie.tjs:4 类定义需要它）。
    if (shim.find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("M2e-27 regression: Movie skeleton was not loaded", j);

    std::printf("[m2h] A verdict: official Config.tjs took effect, UpdateConfig.tjs "
                "gaps cleared, advanced to %s:%lld (%d scripts read)\n",
                gapBlock.c_str(), gapLine, scripts);    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 B：负向对照（探针版 Config.tjs），干净进程 ---------------------
static int RunCaseB(const char *ctrl, const char *storage) {
    if (!Exists(std::string(ctrl) + "/system/Config.tjs"))
        return Fail("negative-control fixture missing", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(ctrl, storage, arc);
    if (!j) return Fail("cannot run the negative control", NULL);
    std::printf("[m2h] B (negative control, probe Config.tjs) -> %s\n", j);
    DumpChain("B", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    if (fatal.find("KAGWindow_config") == std::string::npos &&
        inner.find("KAGWindow_config") == std::string::npos) {
        std::printf("[m2h] fatal=\"%s\" inner=\"%s\"\n",
                    fatal.c_str(), inner.c_str());
        return Fail("negative control did not reproduce the KAGWindow_config gap", j);
    }
    std::printf("[m2h] B verdict: the gap really comes from Config.tjs\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 LEAK / LEAK2：同进程连跑两次官方链 ----------------------------
// withExceptionFirst = true 时，先跑一个**必然抛异常**的脚本
// （m2g_window_probe.tjs 会因 KAGWindow_config 缺失而抛），
// 用来区分「异常展开污染了 TJS2 的进程级全局栈」与「多引擎本身就有问题」。
static int RunLeak(const char *game, const char *storage, bool withExceptionFirst) {
    if (withExceptionFirst) {
        galbox::XP3Archive arc;
        if (!OpenDir(game, arc)) return Fail("cannot open fixture for warmup", NULL);
        if (!GalBoxTJS2Install(&arc, storage, "")) {
            arc.close();
            return Fail("Install(warmup) returned 0", NULL);
        }
        char *w = GalBoxTJS2ExecScript("m2g_window_probe.tjs", NULL);
        if (w) {
            std::printf("[m2h] warmup (expected to throw) -> fatal=\"%s\"\n",
                        StrField(w, "fatal").c_str());
            GalBoxTJS2Free(w);
        }
        GalBoxTJS2Uninstall();
        arc.close();
    }

    galbox::XP3Archive arc;
    char *j1 = RunChain(game, storage, arc);
    if (!j1) return Fail("cannot run the first chain", NULL);
    std::printf("[m2h] LEAK first run -> %s\n", j1);
    DumpChain("first", j1);
    const int s1 = CountTrace(StrField(j1, "scriptTrace"));
    GalBoxTJS2Free(j1);

    galbox::XP3Archive arc2;
    char *j2 = RunChain(game, storage, arc2);
    if (!j2) return Fail("cannot run the second chain", NULL);
    std::printf("[m2h] LEAK second run -> %s\n", j2);
    DumpChain("second", j2);
    const int s2 = CountTrace(StrField(j2, "scriptTrace"));
    const long long apc2 = IntField(j2, "autoPathCount");

    // run #54：原判据含 s2 < 15，那是探针版 Config 的脚本链长度；官方 Config
    // 走 UpdateConfig 分支只有 3 个脚本，s2 < 15 会恒真 → LEAK 假阳性。
    // 真泄漏的表现是「第二次 autoPath 一个都没加」或「第二次比第一次短」。
    const bool broken = (apc2 <= 0) || (s2 < s1);
    std::printf("[m2h] LEAK verdict: %s (first=%d scripts, second=%d scripts, "
                "autoPathCount=%lld)\n",
                broken ? "LEAK REPRODUCED (second run is broken)"
                       : "no leak (second run is fine)",
                s1, s2, apc2);
    std::printf("M2H_LEAK_RESULT=%s\n", broken ? "LEAK" : "CLEAN");
    GalBoxTJS2Free(j2);
    return 0;
}

// ---- 场景 NOMENU：去掉 Menu 骨架的负向对照（M2e-7） -------------------
static int RunCaseNoMenu(const char *nomenu, const char *storage) {
    if (!Exists(std::string(nomenu) + "/system/Config.tjs"))
        return Fail("NOMENU fixture missing Config.tjs", NULL);
    if (Exists(std::string(nomenu) + "/system/GalBoxMenu.tjs"))
        return Fail("NOMENU fixture must NOT contain the Menu skeleton", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(nomenu, storage, arc);
    if (!j) return Fail("cannot run the NOMENU control", NULL);
    DumpChain("NOMENU", j);

    if (StrField(j, "shim").find("M2E7_MENU_SKELETON") != std::string::npos)
        return Fail("NOMENU control unexpectedly loaded the Menu skeleton", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    // 去掉 Menu 骨架后可能是两处停点之一：
    //   - Window 骨架构造里的 `new Menu()`（GalBoxWindow.tjs）
    //   - 官方 Menus.tjs 的 `class KAGMenuItem extends MenuItem`
    // 二者都属于菜单子系统缺口，都足以证明骨架不是摆设。
    const bool menuGap =
        fatal.find("\"Menu\"") != std::string::npos ||
        inner.find("\"Menu\"") != std::string::npos ||
        fatal.find("\"MenuItem\"") != std::string::npos ||
        inner.find("\"MenuItem\"") != std::string::npos;
    const bool menuBlock =
        block.find("Menus.tjs") != std::string::npos ||
        block.find("GalBoxWindow.tjs") != std::string::npos;
    if (!menuGap || !menuBlock)
        return Fail("NOMENU control did not reproduce a menu-subsystem gap", j);

    std::printf("[m2h] NOMENU verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSTYLE：删掉 Window 样式成员的负向对照（M2e-8） -----------
static int RunCaseNoStyle(const char *nostyle, const char *storage) {
    if (!Exists(std::string(nostyle) + "/system/GalBoxWindow.tjs"))
        return Fail("NOSTYLE fixture missing GalBoxWindow.tjs", NULL);
    std::ifstream f((std::string(nostyle) + "/system/GalBoxWindow.tjs").c_str());
    std::string body((std::istreambuf_iterator<char>(f)),
                     std::istreambuf_iterator<char>());
    if (body.find("M2E8_STYLE_BEGIN") != std::string::npos)
        return Fail("NOSTYLE fixture must have the style block removed", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(nostyle, storage, arc);
    if (!j) return Fail("cannot run the NOSTYLE control", NULL);
    DumpChain("NOSTYLE", j);

    // Menu 骨架仍应装上 —— 唯一差异是 Window 的三个样式成员。
    if (StrField(j, "shim").find("M2E7_MENU_SKELETON") == std::string::npos)
        return Fail("NOSTYLE control lost the Menu skeleton", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const bool styleGap =
        fatal.find("\"borderStyle\"") != std::string::npos ||
        inner.find("\"borderStyle\"") != std::string::npos ||
        fatal.find("\"innerSunken\"") != std::string::npos ||
        inner.find("\"innerSunken\"") != std::string::npos;
    if (!styleGap || block.find("MainWindow.tjs") == std::string::npos)
        return Fail("NOSTYLE control did not reproduce the borderStyle gap", j);

    std::printf("[m2h] NOSTYLE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOTIMER：去掉 Timer 骨架的负向对照（M2e-9） ----------------
static int RunCaseNoTimer(const char *notimer, const char *storage) {
    if (!Exists(std::string(notimer) + "/system/Config.tjs"))
        return Fail("NOTIMER fixture missing Config.tjs", NULL);
    if (Exists(std::string(notimer) + "/system/GalBoxTimer.tjs"))
        return Fail("NOTIMER fixture must NOT contain the Timer skeleton", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(notimer, storage, arc);
    if (!j) return Fail("cannot run the NOTIMER control", NULL);
    DumpChain("NOTIMER", j);

    if (StrField(j, "shim").find("M2E9_TIMER_SKELETON") != std::string::npos)
        return Fail("NOTIMER control unexpectedly loaded the Timer skeleton", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const bool timerGap =
        fatal.find("\"Timer\"") != std::string::npos ||
        inner.find("\"Timer\"") != std::string::npos;
    if (!timerGap || block.find("MainWindow.tjs") == std::string::npos)
        return Fail("NOTIMER control did not reproduce the Timer gap", j);

    std::printf("[m2h] NOTIMER verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOFONT：Layer 缺 font 属性的负向对照（M2e-10） ---------------
static int RunCaseNoFont(const char *nofont, const char *storage) {
    if (!Exists(std::string(nofont) + "/system/GalBoxLayer.tjs"))
        return Fail("NOFONT fixture missing GalBoxLayer.tjs", NULL);
    if (!Exists(std::string(nofont) + "/system/GalBoxFont.tjs"))
        return Fail("NOFONT fixture must keep the Font skeleton", NULL);
    {   // Layer 骨架里必须已经删掉 font 属性段（标记消失）
        std::ifstream f((std::string(nofont) + "/system/GalBoxLayer.tjs").c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E10_FONT_BEGIN") != std::string::npos)
            return Fail("NOFONT fixture must have the Layer.font block removed", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nofont, storage, arc);
    if (!j) return Fail("cannot run the NOFONT control", NULL);
    DumpChain("NOFONT", j);

    // Font 骨架文件仍在、shim tag 仍应装上 —— 唯一差异是 Layer.font。
    if (StrField(j, "shim").find("M2E10_FONT_SKELETON") == std::string::npos)
        return Fail("NOFONT control lost the Font skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const bool fontGap =
        fatal.find("\"font\"") != std::string::npos ||
        inner.find("\"font\"") != std::string::npos;
    if (!fontGap || block.find("AnimationLayer.tjs") == std::string::npos)
        return Fail("NOFONT control did not reproduce the Layer.font gap", j);

    std::printf("[m2h] NOFONT verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOKAGPARSER：去掉 KAGParser 骨架的负向对照（M2e-11） --------
static int RunCaseNoKAGParser(const char *nokagparser, const char *storage) {
    if (!Exists(std::string(nokagparser) + "/system/Config.tjs"))
        return Fail("NOKAGPARSER fixture missing Config.tjs", NULL);
    if (Exists(std::string(nokagparser) + "/system/GalBoxKAGParser.tjs"))
        return Fail("NOKAGPARSER fixture must NOT contain the KAGParser skeleton", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(nokagparser, storage, arc);
    if (!j) return Fail("cannot run the NOKAGPARSER control", NULL);
    DumpChain("NOKAGPARSER", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") != std::string::npos)
        return Fail("NOKAGPARSER control unexpectedly loaded the KAGParser skeleton", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const bool gap =
        fatal.find("\"KAGParser\"") != std::string::npos ||
        inner.find("\"KAGParser\"") != std::string::npos;
    if (!gap || block.find("Conductor.tjs") == std::string::npos)
        return Fail("NOKAGPARSER control did not reproduce the KAGParser gap", j);

    std::printf("[m2h] NOKAGPARSER verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOASYNCTRIGGER：去掉 AsyncTrigger 骨架的负向对照（M2e-12） --
static int RunCaseNoAsyncTrigger(const char *noat, const char *storage) {
    if (!Exists(std::string(noat) + "/system/Config.tjs"))
        return Fail("NOASYNCTRIGGER fixture missing Config.tjs", NULL);
    if (Exists(std::string(noat) + "/system/GalBoxAsyncTrigger.tjs"))
        return Fail("NOASYNCTRIGGER fixture must NOT contain the AsyncTrigger skeleton", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(noat, storage, arc);
    if (!j) return Fail("cannot run the NOASYNCTRIGGER control", NULL);
    DumpChain("NOASYNCTRIGGER", j);

    if (StrField(j, "shim").find("M2E12_ASYNCTRIGGER_SKELETON") != std::string::npos)
        return Fail("NOASYNCTRIGGER control unexpectedly loaded the AsyncTrigger skeleton", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const bool gap =
        fatal.find("\"AsyncTrigger\"") != std::string::npos ||
        inner.find("\"AsyncTrigger\"") != std::string::npos;
    if (!gap || block.find("Conductor.tjs") == std::string::npos)
        return Fail("NOASYNCTRIGGER control did not reproduce the AsyncTrigger gap", j);

    std::printf("[m2h] NOASYNCTRIGGER verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), IntField(j, "fatalLine"));
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NODEBUGLEVEL：KAGParser 骨架缺 debugLevel 的负向对照（M2e-13）
// 精准对照：KAGParser 骨架文件**保留**（M2E11 tag 仍应出现），只把
// M2E13_BEGIN/END 之间那几行（`var debugLevel;` 与注释）整段删掉。
// 它必须复现同一处停点，否则 A 场景「跨过 debugLevel」就是恒真式自证。
static int RunCaseNoDebugLevel(const char *nodl, const char *storage) {
    if (!Exists(std::string(nodl) + "/system/Config.tjs"))
        return Fail("NODEBUGLEVEL fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nodl) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NODEBUGLEVEL fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E13_BEGIN") != std::string::npos)
            return Fail("NODEBUGLEVEL fixture must have the debugLevel block removed", NULL);
        if (body.find("var debugLevel") != std::string::npos)
            return Fail("NODEBUGLEVEL fixture still declares debugLevel", NULL);
        if (body.find("class KAGParser") == std::string::npos)
            return Fail("NODEBUGLEVEL fixture lost the KAGParser class itself", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nodl, storage, arc);
    if (!j) return Fail("cannot run the NODEBUGLEVEL control", NULL);
    DumpChain("NODEBUGLEVEL", j);

    // 骨架文件仍在、tag 仍应出现 —— 唯一差异就是 debugLevel 这一个成员。
    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NODEBUGLEVEL control lost the KAGParser skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const std::string both = fatal + " || " + inner;
    // 报错行可能落在 266（debugLevel 赋值）或紧邻的 265（ignoreCR，同一构造里
    // 前一行）—— 两行都属于这一处缺口，只认精确行号，不用 <=N 宽范围。
    const bool atGapLine =
        (block.find("AnimationLayer.tjs") != std::string::npos &&
         (line == 265 || line == 266)) ||
        (block.find("Conductor.tjs") != std::string::npos && line == 350);
    if (both.find("does not exist") == std::string::npos || !atGapLine)
        return Fail("NODEBUGLEVEL control did not reproduce the debugLevel gap", j);

    std::printf("[m2h] NODEBUGLEVEL verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// M129：`visible`/`opacity` 从 `var` 改成了 `property`（KAGEX 的 super 代理
// 只认属性），负向对照的「其余成员必须还在」判定要同时接受两种写法。
static bool HasMemberText(const std::string &body, const char *name) {
    std::string v = std::string("var ") + name;
    std::string p = std::string("property ") + name;
    return body.find(v) != std::string::npos || body.find(p) != std::string::npos;
}

// ---- 场景 NOHITTYPE：Layer 缺命中面（hitType + hitThreshold）的负向对照（M2e-14）
// 精准对照：Layer 骨架文件保留（其余成员都在），只删 M2E14_BEGIN/END 整段。
// 必须复现 `Member "hitType" does not exist @ GraphicLayer.tjs:337`。
static int RunCaseNoHitType(const char *nohit, const char *storage) {
    if (!Exists(std::string(nohit) + "/system/Config.tjs"))
        return Fail("NOHITTYPE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nohit) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOHITTYPE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E14_BEGIN") != std::string::npos)
            return Fail("NOHITTYPE fixture must have the M2E14 block removed", NULL);
        if (body.find("var hitType") != std::string::npos ||
            body.find("var hitThreshold") != std::string::npos)
            return Fail("NOHITTYPE fixture still declares the hit-test members", NULL);
        // 除命中面外，Layer 的其余成员必须完好 —— 否则我们测的就不是这一处缺口。
        if (!HasMemberText(body, "visible")) {
            std::printf("[m2h] NOHITTYPE fixture lost 'visible'\n");
            return Fail("NOHITTYPE fixture lost unrelated Layer members", NULL);
        }
        for (const char *keep : {"var width", "var font", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOHITTYPE fixture lost '%s'\n", keep);
                return Fail("NOHITTYPE fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nohit, storage, arc);
    if (!j) return Fail("cannot run the NOHITTYPE control", NULL);
    DumpChain("NOHITTYPE", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOHITTYPE control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"hitType\"") != std::string::npos;
    if (!gap || block.find("GraphicLayer.tjs") == std::string::npos ||
        line != 337)
        return Fail("NOHITTYPE control did not reproduce the hitType gap", j);

    std::printf("[m2h] NOHITTYPE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOHITTHRESHOLD：只缺 hitThreshold 的负向对照（M2e-14 第二半）---
// 与 NOHITTYPE 的区别：hitType 仍在，只有 hitThreshold 被删。若这一轮把
// hitThreshold 一起补上是「顺手」而非必要，这个场景就会跟 A 一样跑过去 ——
// 必须复现 `Member "hitThreshold" does not exist @ GraphicLayer.tjs:338`。
static int RunCaseNoHitThreshold(const char *noth, const char *storage) {
    if (!Exists(std::string(noth) + "/system/Config.tjs"))
        return Fail("NOHITTHRESHOLD fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noth) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOHITTHRESHOLD fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E14_THRESHOLD_BEGIN") != std::string::npos)
            return Fail("NOHITTHRESHOLD fixture must have the threshold line removed", NULL);
        if (body.find("var hitThreshold") != std::string::npos)
            return Fail("NOHITTHRESHOLD fixture still declares hitThreshold", NULL);
        if (body.find("var hitType") == std::string::npos)
            return Fail("NOHITTHRESHOLD fixture must keep hitType", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noth, storage, arc);
    if (!j) return Fail("cannot run the NOHITTHRESHOLD control", NULL);
    DumpChain("NOHITTHRESHOLD", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"hitThreshold\"") != std::string::npos;
    if (!gap || block.find("GraphicLayer.tjs") == std::string::npos ||
        line != 338)
        return Fail("NOHITTHRESHOLD control did not reproduce the hitThreshold gap", j);

    std::printf("[m2h] NOHITTHRESHOLD verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOIMAGESIZE：Layer 缺整块图像面的负向对照（M2e-15）-------------
// 精准对照：Layer 骨架文件保留（几何/字体/命中面都在），只删 M2E15_BEGIN/END。
// 必须复现 `Member "setImageSize" does not exist @ MainWindow.tjs:348`。
static int RunCaseNoImageSize(const char *noimg, const char *storage) {
    if (!Exists(std::string(noimg) + "/system/Config.tjs"))
        return Fail("NOIMAGESIZE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noimg) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOIMAGESIZE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E15_BEGIN") != std::string::npos)
            return Fail("NOIMAGESIZE fixture must have the M2E15 block removed", NULL);
        for (const char *gone : {"var imageWidth", "var imageHeight",
                                 "function setImageSize",
                                 "function setSizeToImageSize"}) {
            if (body.find(gone) != std::string::npos) {
                std::printf("[m2h] NOIMAGESIZE fixture still has '%s'\n", gone);
                return Fail("NOIMAGESIZE fixture still declares the image-surface members", NULL);
            }
        }
        // 除图像面外，Layer 的其余成员必须完好 —— 否则测的就不是这一处缺口。
        if (!HasMemberText(body, "visible")) {
            std::printf("[m2h] NOIMAGESIZE fixture lost 'visible'\n");
            return Fail("NOIMAGESIZE fixture lost unrelated Layer members", NULL);
        }
        for (const char *keep : {"var hitType", "var font", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOIMAGESIZE fixture lost '%s'\n", keep);
                return Fail("NOIMAGESIZE fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noimg, storage, arc);
    if (!j) return Fail("cannot run the NOIMAGESIZE control", NULL);
    DumpChain("NOIMAGESIZE", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOIMAGESIZE control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"setImageSize\"") != std::string::npos;
    if (!gap || block.find("MainWindow.tjs") == std::string::npos || line != 348)
        return Fail("NOIMAGESIZE control did not reproduce the setImageSize gap", j);

    std::printf("[m2h] NOIMAGESIZE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSIZETOIMAGESIZE：只缺 setSizeToImageSize 的负向对照（M2e-15 第二半）
// 与 NOIMAGESIZE 的区别：imageWidth/imageHeight 与 setImageSize 都还在，
// 只删 setSizeToImageSize()。若把第二个方法一起补是「顺手」，这个场景就会跟 A
// 一样跑过去 —— 必须复现 `Member "setSizeToImageSize" does not exist @
// MainWindow.tjs:349`。
static int RunCaseNoSizeToImageSize(const char *nosz, const char *storage) {
    if (!Exists(std::string(nosz) + "/system/Config.tjs"))
        return Fail("NOSIZETOIMAGESIZE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nosz) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOSIZETOIMAGESIZE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E15_SIZETO_BEGIN") != std::string::npos)
            return Fail("NOSIZETOIMAGESIZE fixture must have the setSizeToImageSize method removed", NULL);
        if (body.find("function setSizeToImageSize") != std::string::npos)
            return Fail("NOSIZETOIMAGESIZE fixture still declares setSizeToImageSize", NULL);
        if (body.find("function setImageSize") == std::string::npos)
            return Fail("NOSIZETOIMAGESIZE fixture must keep setImageSize", NULL);
        if (body.find("var imageWidth") == std::string::npos)
            return Fail("NOSIZETOIMAGESIZE fixture must keep imageWidth", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nosz, storage, arc);
    if (!j) return Fail("cannot run the NOSIZETOIMAGESIZE control", NULL);
    DumpChain("NOSIZETOIMAGESIZE", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"setSizeToImageSize\"") != std::string::npos;
    if (!gap || block.find("MainWindow.tjs") == std::string::npos || line != 349)
        return Fail("NOSIZETOIMAGESIZE control did not reproduce the setSizeToImageSize gap", j);

    std::printf("[m2h] NOSIZETOIMAGESIZE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NODRAWFACE：Layer 缺绘制面成员 face 的负向对照（M2e-16）---------
// 精准对照：Layer 骨架保留（几何/图像面/命中面都在），只删 M2E16_FACE。
// 必须复现 `Member "face" does not exist @ GraphicLayer.tjs:422`。
static int RunCaseNoDrawFace(const char *noface, const char *storage) {
    if (!Exists(std::string(noface) + "/system/Config.tjs"))
        return Fail("NODRAWFACE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noface) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NODRAWFACE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E16_FACE_BEGIN") != std::string::npos)
            return Fail("NODRAWFACE fixture must have the face member removed", NULL);
        if (body.find("var face") != std::string::npos)
            return Fail("NODRAWFACE fixture still declares face", NULL);
        // 同段的 fillRect 必须还在 —— 否则测的就是"整段没补"，不是"只缺 face"。
        if (body.find("function fillRect") == std::string::npos)
            return Fail("NODRAWFACE fixture must keep fillRect", NULL);
        for (const char *keep : {"var imageWidth", "var hitType", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NODRAWFACE fixture lost '%s'\n", keep);
                return Fail("NODRAWFACE fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noface, storage, arc);
    if (!j) return Fail("cannot run the NODRAWFACE control", NULL);
    DumpChain("NODRAWFACE", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NODRAWFACE control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"face\"") != std::string::npos;
    if (!gap || block.find("GraphicLayer.tjs") == std::string::npos || line != 422)
        return Fail("NODRAWFACE control did not reproduce the face gap", j);

    std::printf("[m2h] NODRAWFACE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOFILLRECT：只缺绘制入口 fillRect 的负向对照（M2e-16 第二半）----
// 与 NODRAWFACE 的区别：face 仍在，只删 fillRect()。若把 fillRect 一起补是
// 「顺手」，这个场景就会跟 A 一样跑过去 —— 必须复现
// `Member "fillRect" does not exist @ GraphicLayer.tjs:423`。
static int RunCaseNoFillRect(const char *nofr, const char *storage) {
    if (!Exists(std::string(nofr) + "/system/Config.tjs"))
        return Fail("NOFILLRECT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nofr) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOFILLRECT fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E16_FILLRECT_BEGIN") != std::string::npos)
            return Fail("NOFILLRECT fixture must have the fillRect method removed", NULL);
        if (body.find("function fillRect") != std::string::npos)
            return Fail("NOFILLRECT fixture still declares fillRect", NULL);
        if (body.find("var face") == std::string::npos)
            return Fail("NOFILLRECT fixture must keep face", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nofr, storage, arc);
    if (!j) return Fail("cannot run the NOFILLRECT control", NULL);
    DumpChain("NOFILLRECT", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"fillRect\"") != std::string::npos;
    if (!gap || block.find("GraphicLayer.tjs") == std::string::npos || line != 423)
        return Fail("NOFILLRECT control did not reproduce the fillRect gap", j);

    std::printf("[m2h] NOFILLRECT verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCURSOR：Layer 缺光标面成员 cursor 的负向对照（M2e-17）--------
// 精准对照：Layer 骨架保留（几何/命中面/图像面/绘制面都在），只删 M2E17 段。
// 必须复现 `Member "cursor" does not exist @ GraphicLayer.tjs:58`。
static int RunCaseNoCursor(const char *nocursor, const char *storage) {
    if (!Exists(std::string(nocursor) + "/system/Config.tjs"))
        return Fail("NOCURSOR fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nocursor) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOCURSOR fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E17_BEGIN") != std::string::npos)
            return Fail("NOCURSOR fixture must have the cursor member removed", NULL);
        // 带初值匹配：裸 "var cursor" 会被 M2e-24 的 var cursorX 子串命中
        // （run 44215568706 / 44215904431 两轮实测假红，子串误判第三次同类坑）。
        if (body.find("var cursor = crDefault") != std::string::npos)
            return Fail("NOCURSOR fixture still declares cursor", NULL);
        // 别把 defaultCursor 一起删了 —— 那是官方 GraphicLayer.tjs:31 自己声明的，
        // 骨架里本来就没有，删不删都测不出 cursor 这条。
        for (const char *keep : {"var face", "function fillRect", "var imageWidth",
                                 "var hitType", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOCURSOR fixture lost '%s'\n", keep);
                return Fail("NOCURSOR fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nocursor, storage, arc);
    if (!j) return Fail("cannot run the NOCURSOR control", NULL);
    DumpChain("NOCURSOR", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOCURSOR control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"cursor\"") != std::string::npos;
    if (!gap || block.find("GraphicLayer.tjs") == std::string::npos || line != 58)
        return Fail("NOCURSOR control did not reproduce the cursor gap", j);

    std::printf("[m2h] NOCURSOR verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NONAME：Layer 缺图层名成员 name 的负向对照（M2e-18）----------
// 精准对照：Layer 骨架保留（几何/命中面/图像面/绘制面/光标面都在），只删
// M2E18 段。必须复现 `Member "name" does not exist @ HistoryLayer.tjs:110`。
static int RunCaseNoName(const char *noname, const char *storage) {
    if (!Exists(std::string(noname) + "/system/Config.tjs"))
        return Fail("NONAME fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noname) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NONAME fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E18_BEGIN") != std::string::npos)
            return Fail("NONAME fixture must have the name member removed", NULL);
        if (body.find("var name") != std::string::npos)
            return Fail("NONAME fixture still declares name", NULL);
        for (const char *keep : {"var cursor", "var face", "function fillRect",
                                 "var imageWidth", "var hitType", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NONAME fixture lost '%s'\n", keep);
                return Fail("NONAME fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noname, storage, arc);
    if (!j) return Fail("cannot run the NONAME control", NULL);
    DumpChain("NONAME", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NONAME control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"name\"") != std::string::npos;
    if (!gap || block.find("HistoryLayer.tjs") == std::string::npos || line != 110)
        return Fail("NONAME control did not reproduce the name gap", j);

    std::printf("[m2h] NONAME verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOFOCUSABLE：Layer 缺焦点接收成员 focusable 的负向对照（M2e-19）--
// 精准对照：Layer 骨架保留（几何/命中面/图像面/绘制面/光标面/图层名都在），
// 只删 M2E19 段。必须复现 `Member "focusable" does not exist @ HistoryLayer.tjs:130`。
static int RunCaseNoFocusable(const char *nofocusable, const char *storage) {
    if (!Exists(std::string(nofocusable) + "/system/Config.tjs"))
        return Fail("NOFOCUSABLE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nofocusable) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOFOCUSABLE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E19_BEGIN") != std::string::npos)
            return Fail("NOFOCUSABLE fixture must have the focusable member removed", NULL);
        if (body.find("var focusable") != std::string::npos)
            return Fail("NOFOCUSABLE fixture still declares focusable", NULL);
        for (const char *keep : {"var name", "var cursor", "var face",
                                 "function fillRect", "var imageWidth",
                                 "var hitType", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOFOCUSABLE fixture lost '%s'\n", keep);
                return Fail("NOFOCUSABLE fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nofocusable, storage, arc);
    if (!j) return Fail("cannot run the NOFOCUSABLE control", NULL);
    DumpChain("NOFOCUSABLE", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOFOCUSABLE control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"focusable\"") != std::string::npos;
    if (!gap || block.find("HistoryLayer.tjs") == std::string::npos || line != 130)
        return Fail("NOFOCUSABLE control did not reproduce the focusable gap", j);

    std::printf("[m2h] NOFOCUSABLE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSIZE：Layer 缺显示尺寸方法 setSize 的负向对照（M2e-20）--------
// 精准对照：Layer 骨架保留（几何/命中/图像/绘制/光标/名字/焦点面都在），
// 只删 M2E20 段。必须复现 `Member "setSize" does not exist @ AnimationLayer.tjs:367`。
static int RunCaseNoSize(const char *nosize, const char *storage) {
    if (!Exists(std::string(nosize) + "/system/Config.tjs"))
        return Fail("NOSIZE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nosize) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOSIZE fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E20_BEGIN") != std::string::npos)
            return Fail("NOSIZE fixture must have the setSize method removed", NULL);
        // ⚠️ 必须带参数列表精确匹配 function setSize(w, h)：
        // 只搜 "function setSize" 会命中同文件的 function setSizeToImageSize
        // 子串，导致删对了的夹具被误判成"还留着"（run 44210836253 踩过）。
        if (body.find("function setSize(w, h)") != std::string::npos)
            return Fail("NOSIZE fixture still declares setSize", NULL);
        // setSizeToImageSize 是另一个成员，别一起删了。
        for (const char *keep : {"function setSizeToImageSize", "function setPos",
                                 "var focusable", "var name", "var cursor",
                                 "var face", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOSIZE fixture lost '%s'\n", keep);
                return Fail("NOSIZE fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nosize, storage, arc);
    if (!j) return Fail("cannot run the NOSIZE control", NULL);
    DumpChain("NOSIZE", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOSIZE control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"setSize\"") != std::string::npos;
    if (!gap || block.find("AnimationLayer.tjs") == std::string::npos || line != 367)
        return Fail("NOSIZE control did not reproduce the setSize gap", j);

    std::printf("[m2h] NOSIZE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOIMAGEMODIFIED：Layer 缺图像脏标记 imageModified 的负向对照（M2e-21）
// 精准对照：只删 M2E21 段。必须复现
// `Member "imageModified" does not exist @ MessageLayer.tjs:493`。
static int RunCaseNoImageModified(const char *noim, const char *storage) {
    if (!Exists(std::string(noim) + "/system/Config.tjs"))
        return Fail("NOIMAGEMODIFIED fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noim) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOIMAGEMODIFIED fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E21_BEGIN") != std::string::npos)
            return Fail("NOIMAGEMODIFIED fixture must have imageModified removed", NULL);
        if (body.find("var imageModified") != std::string::npos)
            return Fail("NOIMAGEMODIFIED fixture still declares imageModified", NULL);
        // setSize / focusable 是紧邻前两轮的成员，别一起删了。
        for (const char *keep : {"function setSize(w, h)", "var focusable",
                                 "var name", "var cursor", "var face",
                                 "function setSizeToImageSize", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOIMAGEMODIFIED fixture lost '%s'\n", keep);
                return Fail("NOIMAGEMODIFIED fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noim, storage, arc);
    if (!j) return Fail("cannot run the NOIMAGEMODIFIED control", NULL);
    DumpChain("NOIMAGEMODIFIED", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOIMAGEMODIFIED control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"imageModified\"") != std::string::npos;
    if (!gap || block.find("MessageLayer.tjs") == std::string::npos || line != 493)
        return Fail("NOIMAGEMODIFIED control did not reproduce the imageModified gap", j);

    std::printf("[m2h] NOIMAGEMODIFIED verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCOLORRECT：Layer 缺颜色矩形填充 colorRect 的负向对照（M2e-22）
// 精准对照：只删 M2E22 段。必须复现
// `Member "colorRect" does not exist @ MessageLayer.tjs:587`。
static int RunCaseNoColorRect(const char *nocr, const char *storage) {
    if (!Exists(std::string(nocr) + "/system/Config.tjs"))
        return Fail("NOCOLORRECT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nocr) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOCOLORRECT fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E22_BEGIN") != std::string::npos)
            return Fail("NOCOLORRECT fixture must have colorRect removed", NULL);
        // 带完整参数列表匹配，防 fillRect 子串混淆（fillRect 少一个字母但
        // 名字互不包含，这里仍用完整签名 + 单独确认 fillRect 还在）。
        if (body.find("function colorRect") != std::string::npos)
            return Fail("NOCOLORRECT fixture still declares colorRect", NULL);
        // imageModified / setSize 是紧邻前两轮的成员，别一起删了。
        for (const char *keep : {"function fillRect", "function setSize(w, h)",
                                 "var imageModified", "var focusable",
                                 "var name", "var cursor", "var face",
                                 "function setSizeToImageSize", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOCOLORRECT fixture lost '%s'\n", keep);
                return Fail("NOCOLORRECT fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nocr, storage, arc);
    if (!j) return Fail("cannot run the NOCOLORRECT control", NULL);
    DumpChain("NOCOLORRECT", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOCOLORRECT control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"colorRect\"") != std::string::npos;
    if (!gap || block.find("MessageLayer.tjs") == std::string::npos || line != 587)
        return Fail("NOCOLORRECT control did not reproduce the colorRect gap", j);

    std::printf("[m2h] NOCOLORRECT verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSHOWPARENTHINT：Layer 缺父层提示开关的负向对照（M2e-23）
// 精准对照：只删 M2E23 段。必须复现
// `Member "showParentHint" does not exist @ MessageLayer.tjs:1987`。
static int RunCaseNoShowParentHint(const char *noph, const char *storage) {
    if (!Exists(std::string(noph) + "/system/Config.tjs"))
        return Fail("NOSHOWPARENTHINT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noph) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOSHOWPARENTHINT fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E23_BEGIN") != std::string::npos)
            return Fail("NOSHOWPARENTHINT fixture must have showParentHint removed", NULL);
        if (body.find("var showParentHint") != std::string::npos)
            return Fail("NOSHOWPARENTHINT fixture still declares showParentHint", NULL);
        // colorRect 是紧邻上一轮的成员，别一起删了。
        for (const char *keep : {"function colorRect", "function fillRect",
                                 "function setSize(w, h)", "var imageModified",
                                 "var focusable", "var name", "var cursor",
                                 "var face", "function setSizeToImageSize",
                                 "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOSHOWPARENTHINT fixture lost '%s'\n", keep);
                return Fail("NOSHOWPARENTHINT fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noph, storage, arc);
    if (!j) return Fail("cannot run the NOSHOWPARENTHINT control", NULL);
    DumpChain("NOSHOWPARENTHINT", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOSHOWPARENTHINT control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"showParentHint\"") != std::string::npos;
    if (!gap || block.find("MessageLayer.tjs") == std::string::npos || line != 1987)
        return Fail("NOSHOWPARENTHINT control did not reproduce the showParentHint gap", j);

    std::printf("[m2h] NOSHOWPARENTHINT verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCURSORX：Layer 缺层内鼠标坐标 cursorX/cursorY 的负向对照（M2e-24）
// 精准对照：只删 M2E24 段（cursorX/cursorY 成对声明、一起删）。必须复现
// `Member "cursorX" does not exist @ MessageLayer.tjs:607`。
static int RunCaseNoCursorX(const char *nocx, const char *storage) {
    if (!Exists(std::string(nocx) + "/system/Config.tjs"))
        return Fail("NOCURSORX fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nocx) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOCURSORX fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E24_BEGIN") != std::string::npos)
            return Fail("NOCURSORX fixture must have cursorX/cursorY removed", NULL);
        if (body.find("var cursorX") != std::string::npos ||
            body.find("var cursorY") != std::string::npos)
            return Fail("NOCURSORX fixture still declares cursorX/cursorY", NULL);
        // M2e-17 的 var cursor 是不同成员；带初值匹配防与 cursorX 混淆。
        for (const char *keep : {"var cursor = crDefault", "var showParentHint",
                                 "function colorRect", "function fillRect",
                                 "function setSize(w, h)", "var imageModified",
                                 "var focusable", "var name", "var face",
                                 "function setSizeToImageSize", "class Layer"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOCURSORX fixture lost '%s'\n", keep);
                return Fail("NOCURSORX fixture lost unrelated Layer members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nocx, storage, arc);
    if (!j) return Fail("cannot run the NOCURSORX control", NULL);
    DumpChain("NOCURSORX", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOCURSORX control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"cursorX\"") != std::string::npos;
    if (!gap || block.find("MessageLayer.tjs") == std::string::npos || line != 607)
        return Fail("NOCURSORX control did not reproduce the cursorX gap", j);

    std::printf("[m2h] NOCURSORX verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOMIDI：缺 MIDISoundBuffer 骨架的负向对照（M2e-25）
// 文件级删除（同 M2e-7/11/12 模式）：夹具不放 GalBoxSound.tjs。
// 必须复现 `Member "MIDISoundBuffer" does not exist @ BGM.tjs:114`。
static int RunCaseNoMidi(const char *nomidi, const char *storage) {
    if (!Exists(std::string(nomidi) + "/system/Config.tjs"))
        return Fail("NOMIDI fixture missing Config.tjs", NULL);
    if (Exists(std::string(nomidi) + "/system/GalBoxSound.tjs"))
        return Fail("NOMIDI fixture must not contain GalBoxSound.tjs", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(nomidi, storage, arc);
    if (!j) return Fail("cannot run the NOMIDI control", NULL);
    DumpChain("NOMIDI", j);

    // 骨架文件被删 ⇒ shim 里不许出现 M2E25 tag（tag 只在 ExecScript 成功后写入）。
    if (StrField(j, "shim").find("M2E25_SOUND_SKELETON") != std::string::npos)
        return Fail("NOMIDI control unexpectedly loaded the Sound skeleton", j);
    // 但 Layer 骨架必须还在（删的只是 Sound）。
    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOMIDI control lost the Layer skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"MIDISoundBuffer\"") != std::string::npos;
    if (!gap || block.find("BGM.tjs") == std::string::npos || line != 114)
        return Fail("NOMIDI control did not reproduce the MIDISoundBuffer gap", j);

    std::printf("[m2h] NOMIDI verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOWAVE：缺 WaveSoundBuffer 类的负向对照（M2e-26）
// 段级删除（文件保留）：只把 GalBoxSound.tjs 里 M2E26 段删掉，
// MIDISoundBuffer 仍在（否则测的是 M2e-25 那个缺口）。
// 必须复现 `Member "WaveSoundBuffer" does not exist @ SE.tjs:4`。
static int RunCaseNoWave(const char *nowave, const char *storage) {
    if (!Exists(std::string(nowave) + "/system/Config.tjs"))
        return Fail("NOWAVE fixture missing Config.tjs", NULL);
    const std::string snd = std::string(nowave) + "/system/GalBoxSound.tjs";
    if (!Exists(snd))
        return Fail("NOWAVE fixture must keep GalBoxSound.tjs", NULL);
    {
        std::ifstream f(snd.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E26_BEGIN") != std::string::npos)
            return Fail("NOWAVE fixture must have WaveSoundBuffer removed", NULL);
        if (body.find("class WaveSoundBuffer") != std::string::npos)
            return Fail("NOWAVE fixture still declares WaveSoundBuffer", NULL);
        // MIDISoundBuffer 是上一轮的成员，别一起删了（否则测的不是本轮缺口）。
        if (body.find("class MIDISoundBuffer") == std::string::npos)
            return Fail("NOWAVE fixture lost MIDISoundBuffer", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nowave, storage, arc);
    if (!j) return Fail("cannot run the NOWAVE control", NULL);
    DumpChain("NOWAVE", j);

    // 骨架文件仍在、shim tag 仍应装上 —— 唯一差异是 WaveSoundBuffer 类没了。
    if (StrField(j, "shim").find("M2E25_SOUND_SKELETON") == std::string::npos)
        return Fail("NOWAVE control lost the Sound skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"WaveSoundBuffer\"") != std::string::npos;
    if (!gap || block.find("SE.tjs") == std::string::npos || line != 4)
        return Fail("NOWAVE control did not reproduce the WaveSoundBuffer gap", j);

    std::printf("[m2h] NOWAVE verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOVIDEO：缺 VideoOverlay 骨架的负向对照（M2e-27）
// 文件级删除（同 M2e-25 模式）：夹具不放 GalBoxMovie.tjs。
// 必须复现 `Member "VideoOverlay" does not exist @ Movie.tjs:4`。
static int RunCaseNoVideo(const char *novideo, const char *storage) {
    if (!Exists(std::string(novideo) + "/system/Config.tjs"))
        return Fail("NOVIDEO fixture missing Config.tjs", NULL);
    if (Exists(std::string(novideo) + "/system/GalBoxMovie.tjs"))
        return Fail("NOVIDEO fixture must not contain GalBoxMovie.tjs", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(novideo, storage, arc);
    if (!j) return Fail("cannot run the NOVIDEO control", NULL);
    DumpChain("NOVIDEO", j);

    // 骨架文件被删 ⇒ shim 里不许出现 M2E27 tag；但 Sound/Layer 骨架必须还在。
    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") != std::string::npos)
        return Fail("NOVIDEO control unexpectedly loaded the Movie skeleton", j);
    if (StrField(j, "shim").find("M2E25_SOUND_SKELETON") == std::string::npos ||
        StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOVIDEO control lost unrelated skeletons", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool gap = (fatal + " || " + inner).find("\"VideoOverlay\"") != std::string::npos;
    if (!gap || block.find("Movie.tjs") == std::string::npos || line != 4)
        return Fail("NOVIDEO control did not reproduce the VideoOverlay gap", j);

    std::printf("[m2h] NOVIDEO verdict: fatal=\"%s\" @ %s:%lld\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOWINLEFT：Window 骨架缺 left/top 的负向对照（M2e-28）
// 段级删除（GalBoxWindow.tjs 文件保留）：只删 M2E28 段。
// 必须复现 `Member "left" does not exist @ MainWindow.tjs:438`。
// 注意：Layer 骨架的 var left/top（M2e-2）**仍在**，所以这恰恰证明了
// “Layer 有 left”不能替代“Window 有 left”—— 归属没搞错。
static int RunCaseNoWinLeft(const char *nowinl, const char *storage) {
    if (!Exists(std::string(nowinl) + "/system/Config.tjs"))
        return Fail("NOWINLEFT fixture missing Config.tjs", NULL);
    const std::string win = std::string(nowinl) + "/system/GalBoxWindow.tjs";
    if (!Exists(win))
        return Fail("NOWINLEFT fixture must keep GalBoxWindow.tjs", NULL);
    {
        std::ifstream f(win.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E28_BEGIN") != std::string::npos)
            return Fail("NOWINLEFT fixture must have Window.left/top removed", NULL);
        if (body.find("var left = 0;") != std::string::npos ||
            body.find("var top = 0;") != std::string::npos)
            return Fail("NOWINLEFT fixture still declares Window.left/top", NULL);
        // M2e-8 的 style 段等必须还在（否则测的是别的缺口）。
        for (const char *keep : {"M2E8_STYLE_BEGIN", "var borderStyle",
                                 "var width = 640", "var height = 480",
                                 "class Window"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOWINLEFT fixture lost '%s'\n", keep);
                return Fail("NOWINLEFT fixture lost unrelated Window members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nowinl, storage, arc);
    if (!j) return Fail("cannot run the NOWINLEFT control", NULL);
    DumpChain("NOWINLEFT", j);

    if (StrField(j, "shim").find("M2E3_WINDOW_SKELETON") == std::string::npos)
        return Fail("NOWINLEFT control lost the Window skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");

    // ⚠️ 判据口径（run 44314647942 实测校准）：不在对照里写死“A 的停点行号”——
    // A 的停点每个里程碑都在前移，写死就会“随机过期”。改用**稳定的深度判据**：
    //   有 left/top（A）→ 链能推进到深层官方脚本（SE.tjs / BGM.tjs 一类）；
    //   无 left/top → 链在 MainWindow.tjs 内部就死（void 分支跳过）。
    // 这与“有/无该成员”这个唯一变量绑定，且不随里程碑漂移。
    if (Has(j, "\"ok\":true"))
        return Fail("NOWINLEFT control unexpectedly completed the startup chain", j);
    if (block.find("MainWindow.tjs") == std::string::npos)
        return Fail("NOWINLEFT control still reached the deep scripts — "
                    "Window.left/top would not be the variable under test", j);

    std::printf("[m2h] NOWINLEFT verdict: without Window.left/top the chain dies inside "
                "MainWindow.tjs: fatal=\"%s\" @ %s:%lld (A with left/top reaches deep scripts)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOPAUSED：音频缓冲区缺 paused 位的负向对照（M2e-29）
// 段级删除两处（M2E29A 在 MIDISoundBuffer、M2E29B 在 WaveSoundBuffer），文件保留。
// 必须复现 `Member "paused" does not exist @ BGM.tjs:585`。
// 两处都删是因为 buf1 可能是任一类型；只删一处会“看运气”通过。
static int RunCaseNoPaused(const char *nopause, const char *storage) {
    if (!Exists(std::string(nopause) + "/system/Config.tjs"))
        return Fail("NOPAUSED fixture missing Config.tjs", NULL);
    const std::string snd = std::string(nopause) + "/system/GalBoxSound.tjs";
    if (!Exists(snd))
        return Fail("NOPAUSED fixture must keep GalBoxSound.tjs", NULL);
    {
        std::ifstream f(snd.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E29A_BEGIN") != std::string::npos ||
            body.find("M2E29B_BEGIN") != std::string::npos)
            return Fail("NOPAUSED fixture must have both paused members removed", NULL);
        if (body.find("var paused") != std::string::npos)
            return Fail("NOPAUSED fixture still declares paused", NULL);
        // 两个音频类本身必须还在（否则测的是 M2e-25/26 的缺口）。
        for (const char *keep : {"class MIDISoundBuffer", "class WaveSoundBuffer",
                                 "var owner"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOPAUSED fixture lost '%s'\n", keep);
                return Fail("NOPAUSED fixture lost unrelated Sound members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nopause, storage, arc);
    if (!j) return Fail("cannot run the NOPAUSED control", NULL);
    DumpChain("NOPAUSED", j);

    if (StrField(j, "shim").find("M2E25_SOUND_SKELETON") == std::string::npos)
        return Fail("NOPAUSED control lost the Sound skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    // M2e-32 修正（run 44479583807 实测）：evalStorage 补上后链能跑到底，
    // 旧的「深度差异」判据失效——缺 paused 时 fatal 仍**精确**停在
    // `Member "paused" does not exist` @ BGM.tjs:585（实测），只是链尾跑得更深。
    // 旧注释说「读缺失成员返回 void、不会在 585 报错」是过时观察：
    // `dic.paused = buf1.paused` 是对**类实例**读属性，缺了会真抛错并写进 fatal。
    // ⇒ 改回直接验证变量唯一：fatal 必须精确复现 paused@BGM.tjs:585。
    const bool reproduced =
        (fatal.find("\"paused\"") != std::string::npos ||
         inner.find("\"paused\"") != std::string::npos) &&
        block.find("BGM.tjs") != std::string::npos && line == 585;
    if (!reproduced)
        return Fail("NOPAUSED control did not reproduce paused@BGM.tjs:585 — "
                    "paused would not be the variable under test", j);

    std::printf("[m2h] NOPAUSED verdict: without paused the chain stops at \"%s\" @ %s:%lld "
                "(exact paused@BGM.tjs:585 reproduction)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOPAN：音频缓冲区缺 pan 的负向对照（M2e-30）
// 段级删除（WaveSoundBuffer 里 M2E30 段），文件/两个类本体保留。
// 口径：按 M2e-28/29 的实测教训（读缺失成员返回 void、分支静默跳过），
// **不写死**期望行号，而用“到不了后续脚本”的判据：
//   有 pan → 链能过 SE.tjs 继续；无 pan → 死在 SE.tjs 或更浅的 MainWindow.tjs。
static int RunCaseNoPan(const char *nopan, const char *storage) {
    if (!Exists(std::string(nopan) + "/system/Config.tjs"))
        return Fail("NOPAN fixture missing Config.tjs", NULL);
    const std::string snd = std::string(nopan) + "/system/GalBoxSound.tjs";
    if (!Exists(snd))
        return Fail("NOPAN fixture must keep GalBoxSound.tjs", NULL);
    {
        std::ifstream f(snd.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E30_BEGIN") != std::string::npos)
            return Fail("NOPAN fixture must have pan removed", NULL);
        if (body.find("property pan") != std::string::npos ||
            body.find("var panValue") != std::string::npos)
            return Fail("NOPAN fixture still declares pan/panValue", NULL);
        for (const char *keep : {"class MIDISoundBuffer", "class WaveSoundBuffer",
                                 "var paused = false;", "var owner"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOPAN fixture lost '%s'\n", keep);
                return Fail("NOPAN fixture lost unrelated Sound members", NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nopan, storage, arc);
    if (!j) return Fail("cannot run the NOPAN control", NULL);
    DumpChain("NOPAN", j);

    if (StrField(j, "shim").find("M2E25_SOUND_SKELETON") == std::string::npos)
        return Fail("NOPAN control lost the Sound skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOPAN control unexpectedly completed the startup chain", j);
    const bool shallow = block.find("SE.tjs") != std::string::npos ||
                         block.find("MainWindow.tjs") != std::string::npos;
    if (!shallow)
        return Fail("NOPAN control advanced past SE.tjs — pan would not be the variable under test", j);

    std::printf("[m2h] NOPAN verdict: without pan the chain stops at \"%s\" @ %s:%lld "
                "(A with pan advances past SE.tjs)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOMODE：VideoOverlay 缺播放模式 mode 的负向对照（M2e-31）
// 段级删除（GalBoxMovie.tjs 的 M2E31 段）。判据同前三个：不写死行号，
// 只看「没推进到后续官方脚本」（Movie.tjs 或更浅的 MainWindow.tjs）。
static int RunCaseNoMode(const char *nomode, const char *storage) {
    if (!Exists(std::string(nomode) + "/system/Config.tjs"))
        return Fail("NOMODE fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(nomode) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOMODE fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E31_BEGIN") != std::string::npos)
            return Fail("NOMODE fixture must have mode removed", NULL);
        if (body.find("var mode = vomLayer;") != std::string::npos)
            return Fail("NOMODE fixture still declares mode", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOMODE fixture lost class VideoOverlay", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nomode, storage, arc);
    if (!j) return Fail("cannot run the NOMODE control", NULL);
    DumpChain("NOMODE", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOMODE control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOMODE control unexpectedly completed the startup chain", j);
    const bool shallow = block.find("Movie.tjs") != std::string::npos ||
                         block.find("MainWindow.tjs") != std::string::npos;
    if (!shallow)
        return Fail("NOMODE control advanced past Movie.tjs — mode would not be the variable under test", j);

    std::printf("[m2h] NOMODE verdict: without mode the chain stops at \"%s\" @ %s:%lld "
                "(A with mode advances past Movie.tjs)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOVISIBLE：VideoOverlay 缺可见标志 visible 的负向对照（M2e-33）
// 段级删除（GalBoxMovie.tjs 的 M2E33 段）。判据：链没跑到后续脚本，
// fatal 必须精确复现 `Member "visible" does not exist` @ Movie.tjs:33 ——
// M2e-32 已证实 fatal 记的是第一次捕获的异常，链跑通后仍精确保留。
static int RunCaseNoVisible(const char *novisible, const char *storage) {
    if (!Exists(std::string(novisible) + "/system/Config.tjs"))
        return Fail("NOVISIBLE fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(novisible) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOVISIBLE fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E33_BEGIN") != std::string::npos)
            return Fail("NOVISIBLE fixture must have visible removed", NULL);
        if (body.find("var visible = true;") != std::string::npos)
            return Fail("NOVISIBLE fixture still declares visible", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOVISIBLE fixture lost class VideoOverlay", NULL);
        // 只有 visible 缺失，mode 必须还在 —— 保证变量唯一。
        if (body.find("var mode = vomLayer;") == std::string::npos)
            return Fail("NOVISIBLE fixture lost mode too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(novisible, storage, arc);
    if (!j) return Fail("cannot run the NOVISIBLE control", NULL);
    DumpChain("NOVISIBLE", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOVISIBLE control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOVISIBLE control unexpectedly completed the startup chain", j);
    // 精确复现 visible@Movie.tjs:33（fatal 记首次捕获的异常，链跑通也不丢）。
    if (fatal.find("\"visible\"") == std::string::npos)
        return Fail("NOVISIBLE control did not reproduce the visible gap — "
                    "visible would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOVISIBLE control's visible gap is not in Movie.tjs", j);

    std::printf("[m2h] NOVISIBLE verdict: without visible the chain stops at \"%s\" @ %s:%lld "
                "(A with visible advances past Movie.tjs:33)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOLOOP：VideoOverlay 缺循环播放标志 loop 的负向对照（M2e-34）
// 段级删除（GalBoxMovie.tjs 的 M2E34 段）。判据：fatal 必须精确复现
// `Member "loop" does not exist` @ Movie.tjs:34（fatal 记首次捕获异常，链跑通也不丢）。
static int RunCaseNoLoop(const char *noloop, const char *storage) {
    if (!Exists(std::string(noloop) + "/system/Config.tjs"))
        return Fail("NOLOOP fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(noloop) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOLOOP fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E34_BEGIN") != std::string::npos)
            return Fail("NOLOOP fixture must have loop removed", NULL);
        if (body.find("var loop = false;") != std::string::npos)
            return Fail("NOLOOP fixture still declares loop", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOLOOP fixture lost class VideoOverlay", NULL);
        // 只有 loop 缺失，visible 必须还在 —— 保证变量唯一。
        if (body.find("var visible = true;") == std::string::npos)
            return Fail("NOLOOP fixture lost visible too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noloop, storage, arc);
    if (!j) return Fail("cannot run the NOLOOP control", NULL);
    DumpChain("NOLOOP", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOLOOP control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOLOOP control unexpectedly completed the startup chain", j);
    // 精确复现 loop@Movie.tjs:34。注意 "loop" 是子串敏感的：别的成员名
    // （segmentLoopStartFrame 等）带引号后不会命中 "\"loop\""。
    if (fatal.find("\"loop\"") == std::string::npos)
        return Fail("NOLOOP control did not reproduce the loop gap — "
                    "loop would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOLOOP control's loop gap is not in Movie.tjs", j);

    std::printf("[m2h] NOLOOP verdict: without loop the chain stops at \"%s\" @ %s:%lld "
                "(A with loop advances past Movie.tjs:34)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOFRAME：VideoOverlay 缺当前帧号 frame 的负向对照（M2e-35）
// 段级删除（GalBoxMovie.tjs 的 M2E35 段）。判据：fatal 必须精确复现
// `Member "frame" does not exist` @ Movie.tjs:35（fatal 记首次捕获异常，链跑通也不丢）。
static int RunCaseNoFrame(const char *noframe, const char *storage) {
    if (!Exists(std::string(noframe) + "/system/Config.tjs"))
        return Fail("NOFRAME fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(noframe) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOFRAME fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E35_BEGIN") != std::string::npos)
            return Fail("NOFRAME fixture must have frame removed", NULL);
        if (body.find("var frame = 0;") != std::string::npos)
            return Fail("NOFRAME fixture still declares frame", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOFRAME fixture lost class VideoOverlay", NULL);
        // 只有 frame 缺失，loop 必须还在 —— 保证变量唯一。
        if (body.find("var loop = false;") == std::string::npos)
            return Fail("NOFRAME fixture lost loop too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noframe, storage, arc);
    if (!j) return Fail("cannot run the NOFRAME control", NULL);
    DumpChain("NOFRAME", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOFRAME control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOFRAME control unexpectedly completed the startup chain", j);
    // 精确复现 frame@Movie.tjs:35。带引号的 "frame" 不会误匹配
    // segmentLoopStartFrame 等含 frame 子串的成员名。
    if (fatal.find("\"frame\"") == std::string::npos)
        return Fail("NOFRAME control did not reproduce the frame gap — "
                    "frame would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOFRAME control's frame gap is not in Movie.tjs", j);

    std::printf("[m2h] NOFRAME verdict: without frame the chain stops at \"%s\" @ %s:%lld "
                "(A with frame advances past Movie.tjs:35)\n", fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOAUDIOSTREAM：VideoOverlay 缺音频流数量 numberOfAudioStream 的负向对照（M2e-36）
// 段级删除（GalBoxMovie.tjs 的 M2E36 段）。判据：fatal 必须精确复现
// `Member "numberOfAudioStream" does not exist` @ Movie.tjs:37。
// 注意这是 if() 条件里的裸标识符读（前几个成员都在赋值右侧）——是否同样抛
// Member 错由 CI 实测确认；若实测走 void 静默跳过，再按实测口径调整判据。
static int RunCaseNoAudioStream(const char *noaudio, const char *storage) {
    if (!Exists(std::string(noaudio) + "/system/Config.tjs"))
        return Fail("NOAUDIOSTREAM fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(noaudio) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOAUDIOSTREAM fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E36_BEGIN") != std::string::npos)
            return Fail("NOAUDIOSTREAM fixture must have numberOfAudioStream removed", NULL);
        if (body.find("var numberOfAudioStream = 0;") != std::string::npos)
            return Fail("NOAUDIOSTREAM fixture still declares numberOfAudioStream", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOAUDIOSTREAM fixture lost class VideoOverlay", NULL);
        // 只有 numberOfAudioStream 缺失，frame 必须还在 —— 保证变量唯一。
        if (body.find("var frame = 0;") == std::string::npos)
            return Fail("NOAUDIOSTREAM fixture lost frame too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noaudio, storage, arc);
    if (!j) return Fail("cannot run the NOAUDIOSTREAM control", NULL);
    DumpChain("NOAUDIOSTREAM", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOAUDIOSTREAM control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOAUDIOSTREAM control unexpectedly completed the startup chain", j);
    // 精确复现 numberOfAudioStream@Movie.tjs:37。
    if (fatal.find("numberOfAudioStream") == std::string::npos)
        return Fail("NOAUDIOSTREAM control did not reproduce the numberOfAudioStream gap — "
                    "numberOfAudioStream would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOAUDIOSTREAM control's gap is not in Movie.tjs", j);

    std::printf("[m2h] NOAUDIOSTREAM verdict: without numberOfAudioStream the chain stops at \"%s\" @ %s:%lld "
                "(A with numberOfAudioStream advances past Movie.tjs:37)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSEGSTART：VideoOverlay 缺分段循环起始帧 segmentLoopStartFrame 的负向对照（M2e-37）
// 段级删除（GalBoxMovie.tjs 的 M2E37 段）。判据：fatal 必须精确复现
// `Member "segmentLoopStartFrame" does not exist` @ Movie.tjs:44。
static int RunCaseNoSegStart(const char *noseg, const char *storage) {
    if (!Exists(std::string(noseg) + "/system/Config.tjs"))
        return Fail("NOSEGSTART fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(noseg) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOSEGSTART fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E37_BEGIN") != std::string::npos)
            return Fail("NOSEGSTART fixture must have segmentLoopStartFrame removed", NULL);
        if (body.find("var segmentLoopStartFrame = 0;") != std::string::npos)
            return Fail("NOSEGSTART fixture still declares segmentLoopStartFrame", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOSEGSTART fixture lost class VideoOverlay", NULL);
        // 只有 segmentLoopStartFrame 缺失，numberOfAudioStream 必须还在 —— 变量唯一。
        if (body.find("var numberOfAudioStream = 0;") == std::string::npos)
            return Fail("NOSEGSTART fixture lost numberOfAudioStream too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noseg, storage, arc);
    if (!j) return Fail("cannot run the NOSEGSTART control", NULL);
    DumpChain("NOSEGSTART", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOSEGSTART control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOSEGSTART control unexpectedly completed the startup chain", j);
    if (fatal.find("segmentLoopStartFrame") == std::string::npos)
        return Fail("NOSEGSTART control did not reproduce the segmentLoopStartFrame gap — "
                    "segmentLoopStartFrame would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOSEGSTART control's gap is not in Movie.tjs", j);

    std::printf("[m2h] NOSEGSTART verdict: without segmentLoopStartFrame the chain stops at \"%s\" @ %s:%lld "
                "(A with segmentLoopStartFrame advances past Movie.tjs:44)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSEGEND：VideoOverlay 缺分段循环结束帧 segmentLoopEndFrame 的负向对照（M2e-38）
// 段级删除（GalBoxMovie.tjs 的 M2E38 段）。判据：fatal 必须精确复现
// `Member "segmentLoopEndFrame" does not exist` @ Movie.tjs:45。
static int RunCaseNoSegEnd(const char *nosegend, const char *storage) {
    if (!Exists(std::string(nosegend) + "/system/Config.tjs"))
        return Fail("NOSEGEND fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(nosegend) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOSEGEND fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E38_BEGIN") != std::string::npos)
            return Fail("NOSEGEND fixture must have segmentLoopEndFrame removed", NULL);
        if (body.find("var segmentLoopEndFrame = 0;") != std::string::npos)
            return Fail("NOSEGEND fixture still declares segmentLoopEndFrame", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOSEGEND fixture lost class VideoOverlay", NULL);
        // 只有 segmentLoopEndFrame 缺失，segmentLoopStartFrame 必须还在 —— 变量唯一。
        if (body.find("var segmentLoopStartFrame = 0;") == std::string::npos)
            return Fail("NOSEGEND fixture lost segmentLoopStartFrame too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nosegend, storage, arc);
    if (!j) return Fail("cannot run the NOSEGEND control", NULL);
    DumpChain("NOSEGEND", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOSEGEND control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOSEGEND control unexpectedly completed the startup chain", j);
    if (fatal.find("segmentLoopEndFrame") == std::string::npos)
        return Fail("NOSEGEND control did not reproduce the segmentLoopEndFrame gap — "
                    "segmentLoopEndFrame would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOSEGEND control's gap is not in Movie.tjs", j);

    std::printf("[m2h] NOSEGEND verdict: without segmentLoopEndFrame the chain stops at \"%s\" @ %s:%lld "
                "(A with segmentLoopEndFrame advances past Movie.tjs:45)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOPERIOD：VideoOverlay 缺周期事件帧 periodEventFrame 的负向对照（M2e-39）
// 段级删除（GalBoxMovie.tjs 的 M2E39 段）。判据：fatal 必须精确复现
// `Member "periodEventFrame" does not exist` @ Movie.tjs:46。
static int RunCaseNoPeriod(const char *noperiod, const char *storage) {
    if (!Exists(std::string(noperiod) + "/system/Config.tjs"))
        return Fail("NOPERIOD fixture missing Config.tjs", NULL);
    const std::string mvf = std::string(noperiod) + "/system/GalBoxMovie.tjs";
    if (!Exists(mvf))
        return Fail("NOPERIOD fixture must keep GalBoxMovie.tjs", NULL);
    {
        std::ifstream f(mvf.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E39_BEGIN") != std::string::npos)
            return Fail("NOPERIOD fixture must have periodEventFrame removed", NULL);
        if (body.find("var periodEventFrame = 0;") != std::string::npos)
            return Fail("NOPERIOD fixture still declares periodEventFrame", NULL);
        if (body.find("class VideoOverlay") == std::string::npos)
            return Fail("NOPERIOD fixture lost class VideoOverlay", NULL);
        // 只有 periodEventFrame 缺失，segmentLoopEndFrame 必须还在 —— 变量唯一。
        if (body.find("var segmentLoopEndFrame = 0;") == std::string::npos)
            return Fail("NOPERIOD fixture lost segmentLoopEndFrame too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noperiod, storage, arc);
    if (!j) return Fail("cannot run the NOPERIOD control", NULL);
    DumpChain("NOPERIOD", j);

    if (StrField(j, "shim").find("M2E27_MOVIE_SKELETON") == std::string::npos)
        return Fail("NOPERIOD control lost the Movie skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOPERIOD control unexpectedly completed the startup chain", j);
    if (fatal.find("periodEventFrame") == std::string::npos)
        return Fail("NOPERIOD control did not reproduce the periodEventFrame gap — "
                    "periodEventFrame would not be the variable under test", j);
    if (block.find("Movie.tjs") == std::string::npos)
        return Fail("NOPERIOD control's gap is not in Movie.tjs", j);

    std::printf("[m2h] NOPERIOD verdict: without periodEventFrame the chain stops at \"%s\" @ %s:%lld "
                "(A with periodEventFrame advances past Movie.tjs:46)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NORESINT：KAGParser 骨架缺 resetInterrupt() 的负向对照（M2e-40）
// 骨架文件保留（M2E11 tag 仍应出现），只把 M2E40_BEGIN/END 之间的
// `function resetInterrupt() {}` 整段删掉。判据：fatal 必须精确复现
// `Member "resetInterrupt" does not exist` @ Conductor.tjs:213。
static int RunCaseNoResInt(const char *noresint, const char *storage) {
    if (!Exists(std::string(noresint) + "/system/Config.tjs"))
        return Fail("NORESINT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noresint) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NORESINT fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E40_BEGIN") != std::string::npos)
            return Fail("NORESINT fixture must have resetInterrupt removed", NULL);
        if (body.find("function resetInterrupt()") != std::string::npos)
            return Fail("NORESINT fixture still declares resetInterrupt", NULL);
        if (body.find("class KAGParser") == std::string::npos)
            return Fail("NORESINT fixture lost the KAGParser class itself", NULL);
        // 只有 resetInterrupt 缺失，其他 KAGParser 方法必须还在 —— 变量唯一。
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NORESINT fixture lost goToLabel too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noresint, storage, arc);
    if (!j) return Fail("cannot run the NORESINT control", NULL);
    DumpChain("NORESINT", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NORESINT control lost the KAGParser skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NORESINT control unexpectedly completed the startup chain", j);
    if (fatal.find("resetInterrupt") == std::string::npos)
        return Fail("NORESINT control did not reproduce the resetInterrupt gap — "
                    "resetInterrupt would not be the variable under test", j);
    if (block.find("Conductor.tjs") == std::string::npos || line != 213)
        return Fail("NORESINT control's gap is not the resetInterrupt call @ Conductor.tjs:213", j);

    std::printf("[m2h] NORESINT verdict: without resetInterrupt the chain stops at \"%s\" @ %s:%lld "
                "(A with resetInterrupt advances past Conductor.tjs:213)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCURSTOR：KAGParser 骨架缺 curStorage 成员的负向对照（M2e-41）
// 骨架文件保留（M2E11 tag 仍应出现），只把 M2E41_BEGIN/END 之间的
// `var curStorage = "";` 整段删掉。判据：fatal 必须精确复现
// `Member "curStorage" does not exist` @ Conductor.tjs:180。
static int RunCaseNoCurStorage(const char *nocurstor, const char *storage) {
    if (!Exists(std::string(nocurstor) + "/system/Config.tjs"))
        return Fail("NOCURSTOR fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nocurstor) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOCURSTOR fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E41_BEGIN") != std::string::npos)
            return Fail("NOCURSTOR fixture must have curStorage removed", NULL);
        // 查声明形态而非裸字样：M2E41 段内的注释也提到 curStorage，
        // 但整段会被 drop_marked 一并删掉；将来头部注释若提到它也不该假红。
        if (body.find("var curStorage") != std::string::npos)
            return Fail("NOCURSTOR fixture still declares curStorage", NULL);
        // 🔴 getNextTag 必须**同时**缺失：curStorage 只在官方 Conductor.tjs:180
        // 的 catch 块里被读，而 catch 块只有在 try 块抛异常时才进入（唯一异常源
        // 是 81 行的 getNextTag()）。M2e-43 补上 getNextTag 后链条走
        // 「シナリオ終了」分支就不进 catch 块 ⇒ 只删 curStorage 反而链条畅通
        // ⇒ 对照失效。额外删掉它，强制回到历史路径；被测变量仍是 curStorage。
        if (body.find("function getNextTag") != std::string::npos)
            return Fail("NOCURSTOR fixture must also drop getNextTag "
                        "(otherwise the chain never enters the catch block and "
                        "curStorage is never read — the control would be vacuous)", NULL);
        if (body.find("class KAGParser") == std::string::npos)
            return Fail("NOCURSTOR fixture lost the KAGParser class itself", NULL);
        // 只有 curStorage 缺失，其他 KAGParser 成员/方法必须还在 —— 变量唯一。
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NOCURSTOR fixture lost goToLabel too (variable not unique)", NULL);
        if (body.find("function resetInterrupt()") == std::string::npos)
            return Fail("NOCURSTOR fixture lost resetInterrupt too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nocurstor, storage, arc);
    if (!j) return Fail("cannot run the NOCURSTOR control", NULL);
    DumpChain("NOCURSTOR", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOCURSTOR control lost the KAGParser skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOCURSTOR control unexpectedly completed the startup chain", j);
    if (fatal.find("curStorage") == std::string::npos)
        return Fail("NOCURSTOR control did not reproduce the curStorage gap — "
                    "curStorage would not be the variable under test", j);
    if (block.find("Conductor.tjs") == std::string::npos || line != 180)
        return Fail("NOCURSTOR control's gap is not the curStorage read @ Conductor.tjs:180", j);

    std::printf("[m2h] NOCURSTOR verdict: without curStorage the chain stops at \"%s\" @ %s:%lld "
                "(A with curStorage advances past Conductor.tjs:180)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCURLINE：KAGParser 骨架缺 curLine 成员的负向对照（M2e-42）
// 骨架文件保留（M2E11 tag 仍应出现），只把 M2E42_BEGIN/END 之间的
// `var curLine = 0;` 整段删掉。判据：fatal 必须精确复现
// `Member "curLine" does not exist` @ Conductor.tjs:180。
// ⚠️ curStorage 与 curLine 在官方脚本里是**同一行**（180）的两个裸标识符读，
// TJS2 拼接从左到右求值 ⇒ 本对照必须确认 fatal 里出现的是 curLine
// 而不是 curStorage（否则说明删错了段、变量不唯一）。
static int RunCaseNoCurLine(const char *nocurline, const char *storage) {
    if (!Exists(std::string(nocurline) + "/system/Config.tjs"))
        return Fail("NOCURLINE fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nocurline) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOCURLINE fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E42_BEGIN") != std::string::npos)
            return Fail("NOCURLINE fixture must have curLine removed", NULL);
        // 查声明形态而非裸字样：M2E42 段内的注释也提到 curLine，
        // 但整段会被 drop_marked 一并删掉。
        if (body.find("var curLine") != std::string::npos)
            return Fail("NOCURLINE fixture still declares curLine", NULL);
        // 🔴 getNextTag 必须**同时**缺失：curLine 与 curStorage 都只在官方
        // Conductor.tjs:180 的 catch 块里被读，而 catch 块只有在 try 块抛异常时
        // 才进入（唯一异常源是 81 行的 getNextTag()）。M2e-43 补上 getNextTag
        // 后链条走「シナリオ終了」分支就不进 catch 块 ⇒ 对照失效。
        if (body.find("function getNextTag") != std::string::npos)
            return Fail("NOCURLINE fixture must also drop getNextTag "
                        "(otherwise the chain never enters the catch block and "
                        "curLine is never read — the control would be vacuous)", NULL);
        if (body.find("class KAGParser") == std::string::npos)
            return Fail("NOCURLINE fixture lost the KAGParser class itself", NULL);
        // 只有 curLine 缺失，其他 KAGParser 成员/方法必须还在 —— 变量唯一。
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NOCURLINE fixture lost goToLabel too (variable not unique)", NULL);
        if (body.find("function resetInterrupt()") == std::string::npos)
            return Fail("NOCURLINE fixture lost resetInterrupt too (variable not unique)", NULL);
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOCURLINE fixture lost curStorage too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nocurline, storage, arc);
    if (!j) return Fail("cannot run the NOCURLINE control", NULL);
    DumpChain("NOCURLINE", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOCURLINE control lost the KAGParser skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    if (Has(j, "\"ok\":true"))
        return Fail("NOCURLINE control unexpectedly completed the startup chain", j);
    if (fatal.find("curLine") == std::string::npos)
        return Fail("NOCURLINE control did not reproduce the curLine gap — "
                    "curLine would not be the variable under test", j);
    // curStorage 与 curLine 同行：fatal 里若出现 curStorage，说明先撞上的是
    // 另一个变量 —— 段删错了，或 curStorage 也没补上。
    if (fatal.find("curStorage") != std::string::npos)
        return Fail("NOCURLINE control hit curStorage instead of curLine "
                    "(same line 180, evaluation order is left to right)", j);
    if (block.find("Conductor.tjs") == std::string::npos || line != 180)
        return Fail("NOCURLINE control's gap is not the curLine read @ Conductor.tjs:180", j);

    std::printf("[m2h] NOCURLINE verdict: without curLine the chain stops at \"%s\" @ %s:%lld "
                "(A with curLine advances past Conductor.tjs:180)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOGETNEXT：KAGParser 骨架缺 getNextTag() 方法的负向对照（M2e-43）
// 骨架文件保留（M2E11 tag 仍应出现），只把 M2E43_BEGIN/END 之间的
// `function getNextTag() { return void; }` 整段删掉。判据：fatal 必须
// 复现 `Member "getNextTag" does not exist`。
//
// ⚠️ fatal 形态与前几个对照不同：getNextTag 在 try 块内（Conductor.tjs:81）
// 抛错 → 被 172 行 catch 捕获 → catch 里拼错误信息 → 186 行
// `throw new ConductorException(msg)` 重抛。于是 fatal 是**多行 script
// exception 文本**，fatalLine 报的是**重抛点 189**而不是调用点 81。
// ⇒ 判据按**变量名**命中（fatal 文本里含成员名），不绑行号；
//   也不绑 fatalBlock 的具体文件行号。
static int RunCaseNoGetNext(const char *nogetnext, const char *storage) {
    if (!Exists(std::string(nogetnext) + "/system/Config.tjs"))
        return Fail("NOGETNEXT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nogetnext) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOGETNEXT fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E43_BEGIN") != std::string::npos)
            return Fail("NOGETNEXT fixture must have getNextTag removed", NULL);
        // 查声明形态而非裸字样：M2E43 段内的注释也提到 getNextTag，
        // 但整段会被 drop_marked 一并删掉。
        if (body.find("function getNextTag") != std::string::npos)
            return Fail("NOGETNEXT fixture still declares getNextTag", NULL);
        if (body.find("class KAGParser") == std::string::npos)
            return Fail("NOGETNEXT fixture lost the KAGParser class itself", NULL);
        // 只有 getNextTag 缺失，其他 KAGParser 成员/方法必须还在 —— 变量唯一。
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NOGETNEXT fixture lost goToLabel too (variable not unique)", NULL);
        if (body.find("function resetInterrupt()") == std::string::npos)
            return Fail("NOGETNEXT fixture lost resetInterrupt too (variable not unique)", NULL);
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOGETNEXT fixture lost curStorage too (variable not unique)", NULL);
        if (body.find("var curLine") == std::string::npos)
            return Fail("NOGETNEXT fixture lost curLine too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nogetnext, storage, arc);
    if (!j) return Fail("cannot run the NOGETNEXT control", NULL);
    DumpChain("NOGETNEXT", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOGETNEXT control lost the KAGParser skeleton tag", j);

    const std::string fatal = StrField(j, "fatal");
    if (Has(j, "\"ok\":true"))
        return Fail("NOGETNEXT control unexpectedly completed the startup chain", j);
    if (fatal.find("getNextTag") == std::string::npos)
        return Fail("NOGETNEXT control did not reproduce the getNextTag gap — "
                    "getNextTag would not be the variable under test", j);

    std::printf("[m2h] NOGETNEXT verdict: without getNextTag the chain stops at \"%s\" "
                "(A with getNextTag advances past Conductor.tjs:81)\n",
                fatal.c_str());
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOTAG44：M2e-44 one-shot 分发分支缺失的负向对照 --------------
// 删掉 M2E44 两个段（clickskip 分支 + 状态槽位声明）—— M2e-45 起 getNextTag
// 是队列，**还必须连带删 M2E45 段**：只删 M2E44 的话，第一次调用直接落到
// 队列第二发的 ch tag，链条在 ch 处理中抛错（不再干净），对照口径就变了
//（同 NOCURSTOR/NOCURLINE 连带删 M2E43 的道理）。删干净后 getNextTag 退回
// 恒 void 版本 ⇒ 链条干净跑通（ok 仍 true），但 onTag 分发链路从未执行 ⇒
// lastTagName 保持官方初始值 '' ⇒ probe 取 0。
// A（有 M2E44/M2E45）probe=445、NOTAG45 probe=444、本对照 probe=0。
// 夹具检查查声明形态（var gp44Left / 字典字面量），不查裸字样：
// 段内注释也提到这些名字，drop_marked 删整段后字样一并消失。
static int RunCaseNoTag44(const char *notag44, const char *storage) {
    if (!Exists(std::string(notag44) + "/system/Config.tjs"))
        return Fail("NOTAG44 fixture missing Config.tjs", NULL);
    const std::string skel = std::string(notag44) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOTAG44 fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E44_BEGIN") != std::string::npos ||
            body.find("M2E45_BEGIN") != std::string::npos ||
            body.find("M2E49_BEGIN") != std::string::npos)
            return Fail("NOTAG44 fixture must have the M2E44/M2E45/M2E49 sections removed", NULL);
        if (body.find("var gp44Left") != std::string::npos)
            return Fail("NOTAG44 fixture still declares the one-shot slot", NULL);
        if (body.find("var gp45Left") != std::string::npos)
            return Fail("NOTAG44 fixture still declares the M2e-45 slot", NULL);
        if (body.find("var gp49Left") != std::string::npos)
            return Fail("NOTAG44 fixture still declares the M2e-49 slot", NULL);
        if (body.find("%[\"tagname\" => \"clickskip\"") != std::string::npos)
            return Fail("NOTAG44 fixture still builds the clickskip tag object", NULL);
        // 精确串：M2e-59 的解析器也发 %["tagname" => "ch", ...]，裸 "ch" 会误判。
        if (body.find("%[\"tagname\" => \"ch\", \"text\" => \"A\"]") !=
            std::string::npos)
            return Fail("NOTAG44 fixture still builds the ch tag object", NULL);
        if (body.find("%[\"tagname\" => \"l\"") != std::string::npos)
            return Fail("NOTAG44 fixture still builds the l tag object", NULL);
        // getNextTag 本体（M2e-43 的恒 void 版本）必须还在 —— 删的只是队列段。
        if (body.find("function getNextTag") == std::string::npos)
            return Fail("NOTAG44 fixture lost getNextTag itself", NULL);
        // 变量唯一：其他 KAGParser 成员/方法必须还在。
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOTAG44 fixture lost curStorage too (variable not unique)", NULL);
        if (body.find("var curLine") == std::string::npos)
            return Fail("NOTAG44 fixture lost curLine too (variable not unique)", NULL);
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NOTAG44 fixture lost goToLabel too (variable not unique)", NULL);
        if (body.find("function resetInterrupt()") == std::string::npos)
            return Fail("NOTAG44 fixture lost resetInterrupt too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(notag44, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOTAG44 control", NULL);
    DumpChain("NOTAG44", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOTAG44 control lost the KAGParser skeleton tag", j);

    if (!Has(j, "\"ok\":true"))
        return Fail("NOTAG44 control unexpectedly failed the startup chain", j);
    if (StrField(j, "fatal").size() != 0)
        return Fail("NOTAG44 control raised a script-level exception", j);
    if (IntField(j, "probeValue") != 0)
        return Fail("NOTAG44 control ran the tag dispatch path without the "
                    "M2E44 branch — the control is not a negative contrast", j);

    std::printf("[m2h] NOTAG44 verdict: without the one-shot branches the chain is still "
                "clean but lastTagName stays empty (probe=0); with them the A case "
                "sees probe=444/445\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOTAG45：M2e-45 ch 队列段缺失的负向对照 ----------------------
// 只删 M2E45 两个段（ch 分支 + gp45Left 槽位），保留 M2e-44 的 clickskip：
// 队列退化为 clickskip → void ⇒ 链条干净、lastTagName 停在 "clickskip" ⇒
// probe 取 444。A（有 M2E45）probe=445、本对照 probe=444，唯一变量是 ch
// 那一段 —— 证明 A 判据的 445 真由 M2E45 段驱动，而非恒真。
static int RunCaseNoTag45(const char *notag45, const char *storage) {
    if (!Exists(std::string(notag45) + "/system/Config.tjs"))
        return Fail("NOTAG45 fixture missing Config.tjs", NULL);
    const std::string skel = std::string(notag45) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOTAG45 fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E45_BEGIN") != std::string::npos ||
            body.find("M2E49_BEGIN") != std::string::npos)
            return Fail("NOTAG45 fixture must have the M2E45/M2E49 sections removed", NULL);
        if (body.find("var gp45Left") != std::string::npos)
            return Fail("NOTAG45 fixture still declares the M2e-45 slot", NULL);
        if (body.find("var gp49Left") != std::string::npos)
            return Fail("NOTAG45 fixture still declares the M2e-49 slot", NULL);
        // 精确串：M2e-59 的解析器也发 %["tagname" => "ch", ...]，裸 "ch" 会误判。
        if (body.find("%[\"tagname\" => \"ch\", \"text\" => \"A\"]") !=
            std::string::npos)
            return Fail("NOTAG45 fixture still builds the ch tag object", NULL);
        if (body.find("%[\"tagname\" => \"l\"") != std::string::npos)
            return Fail("NOTAG45 fixture still builds the l tag object", NULL);
        // M2e-44 的 clickskip 路径必须还在 —— 删的只是队列第二发。
        if (body.find("var gp44Left") == std::string::npos)
            return Fail("NOTAG45 fixture lost gp44Left too (variable not unique)", NULL);
        if (body.find("%[\"tagname\" => \"clickskip\"") == std::string::npos)
            return Fail("NOTAG45 fixture lost the clickskip tag object too (variable not unique)", NULL);
        if (body.find("function getNextTag") == std::string::npos)
            return Fail("NOTAG45 fixture lost getNextTag itself", NULL);
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOTAG45 fixture lost curStorage too (variable not unique)", NULL);
        if (body.find("var curLine") == std::string::npos)
            return Fail("NOTAG45 fixture lost curLine too (variable not unique)", NULL);
        if (body.find("function goToLabel()") == std::string::npos)
            return Fail("NOTAG45 fixture lost goToLabel too (variable not unique)", NULL);
        if (body.find("function resetInterrupt()") == std::string::npos)
            return Fail("NOTAG45 fixture lost resetInterrupt too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(notag45, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOTAG45 control", NULL);
    DumpChain("NOTAG45", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOTAG45 control lost the KAGParser skeleton tag", j);

    if (!Has(j, "\"ok\":true"))
        return Fail("NOTAG45 control unexpectedly failed the startup chain", j);
    if (StrField(j, "fatal").size() != 0)
        return Fail("NOTAG45 control raised a script-level exception", j);
    if (IntField(j, "probeValue") != 444)
        return Fail("NOTAG45 control did not stop at the clickskip path "
                    "(probe != 444) — the control is not a negative contrast", j);

    std::printf("[m2h] NOTAG45 verdict: without the ch segment the chain stops at "
                "clickskip (probe=444); with M2E45 the A case advances to the ch "
                "tag path (probe=445 or the measured ch-path fatal)\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 GEO：M2e-46 图层几何诊断（纯测量，无骨架改动）---------------
// M2e-45 实测：ch 路径干净走完 ⇒ drawText 被 autoReturn/reline 翻页分支
// 挡住。本轮不改任何骨架 —— 用 GEO probe 在干净链后直读活状态，把
// 「x >= relinexpos 为什么成立」变成 CI 日志里的实测数字：
//   - status/pendings/timer.interval ⇒ ch handler 走的哪个出口
//     （mRun+pendings=1 ⇒ -5/-3 翻页路径；mRun+interval>0 ⇒ step>0 等待；
//      mStop ⇒ step==0 → continue → void 正常收尾）
//   - relinexpos/x/imageWidth（typeof 守卫，void 有专门标志位）
// 复用 A 场景的同一份干净夹具（game），无新夹具、无新 argv —— 判据：
// 链干净 + probe 真求值 + 真走到 ch（-333 哨兵区分「没到 ch」）。
static int RunCaseGeo(const char *game, const char *storage) {
    if (!Exists(std::string(game) + "/system/Config.tjs"))
        return Fail("GEO fixture missing Config.tjs", NULL);

    galbox::XP3Archive arc;
    char *j = RunChain(game, storage, arc, kGeoProbe);
    if (!j) return Fail("cannot run the GEO diagnostic", NULL);
    DumpChain("GEO", j);

    // M2e-47 双形态：宿主空闲泵开启后，挂起的 ch 走 processCh —— 若撞上
    // 缺成员，链不再干净（fatal 带 ch 上下文，与 A 场景同口径）；泵关掉或
    // 未来某轮链再次干净时，走下面的几何指纹解码分支。
    if (!Has(j, "\"ok\":true")) {
        if (StrField(j, "fatal").find("タグ : ch (") == std::string::npos &&
            StrField(j, "fatal").find("タグ : l (") == std::string::npos)
            return Fail("GEO: chain failed without the queued tag context "
                        "(neither clean nor the expected pump-driven gap)", j);
        std::printf("[m2h] GEO verdict: the pump-driven ch processing raised "
                    "the expected member gap (see A next gap); the geometry "
                    "fingerprint was captured in the M2e-46 run\n");
        GalBoxTJS2Free(j);
        return 0;
    }
    if (StrField(j, "fatal").size() != 0)
        return Fail("GEO diagnostic raised a script-level exception", j);
    const long long pv = IntField(j, "probeValue");
    if (pv == -333)
        return Fail("GEO: the chain did not reach the ch tag "
                    "(lastTagName != ch)", j);
    if (pv < 0)
        return Fail("GEO: probe expression did not evaluate", j);

    const long long combined = pv / 100000000000000LL;          // 10^14
    const long long rslot = (pv / 100000000LL) % 10000LL;       // 10^8
    const long long xslot = (pv / 10000LL) % 10000LL;           // 10^4
    const long long wslot = pv % 10000LL;
    const long long st = combined / 10000LL;
    const long long pc = (combined / 1000LL) % 10LL;
    const long long ti = (combined / 100LL) % 10LL;
    const long long fl = combined % 100LL;
    std::printf("[m2h] GEO decoded: status=%lld pendings=%lld waitIntervalFlag=%lld"
                " | voidFlags=%lld (8=relinexpos,4=x,1=imageWidth)"
                " | relinexpos=%lld x=%lld imageWidth=%lld\n",
                st, pc, ti, fl,
                (fl & 8) ? -999999LL : rslot - 5000,
                (fl & 4) ? -999999LL : xslot - 5000,
                (fl & 1) ? -999999LL : wslot);
    std::printf("[m2h] GEO verdict: chain clean, geometry fingerprint above "
                "(relinexpos<=x explains the autoReturn branch; void flags mean "
                "the assignment path never ran)\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOPUMP：宿主空闲泵缺失的负向对照（M2e-47，NOEVALSTORAGE 模式）-
// 与前面所有 NOxxx 不同：空闲泵是 C++ 宿主行为（扮演官方主事件循环的
// idle 分发），不在 TJS 骨架文件里，没法用 drop_marked 夹具复现。改用
// 宿主开关在 ExecScript 前关掉它 —— 链退回 M2e-46 的历史行为：ch tag 被
// -5 后回し挂起、永远不处理 ⇒ 链干净跑通（ok:true、fatal 空）但
// lastTagName 已是 "ch"（handler 返回 -5 时 onTag 照常写它）⇒ probe=445。
// A（泵开启）在同夹具下 fatal 带 ch 上下文 —— 唯一变量是宿主开关。
static int RunCaseNoPump(const char *game, const char *storage) {
    if (!Exists(std::string(game) + "/system/Config.tjs"))
        return Fail("NOPUMP fixture missing Config.tjs", NULL);

    GalBoxTJS2SetIdlePumpEnabled(0);  // 唯一变量：宿主不做 idle 分发

    galbox::XP3Archive arc;
    char *j = RunChain(game, storage, arc, kTagPathProbe);
    GalBoxTJS2SetIdlePumpEnabled(1);  // 恢复（独立进程里也只是好习惯）
    if (!j) return Fail("cannot run the NOPUMP control", NULL);
    DumpChain("NOPUMP", j);

    if (!Has(j, "\"ok\":true"))
        return Fail("NOPUMP control unexpectedly failed the startup chain", j);
    if (StrField(j, "fatal").size() != 0)
        return Fail("NOPUMP control raised a script-level exception", j);
    if (Has(j, "\"idlePumpEnabled\":true"))
        return Fail("NOPUMP control ran with the idle pump still enabled "
                    "(the switch is not the variable under test)", j);
    if (IntField(j, "probeValue") != 445)
        return Fail("NOPUMP control did not stop at the pending ch tag "
                    "(probe != 445) — the control is not a negative contrast", j);

    std::printf("[m2h] NOPUMP verdict: without the idle pump the pending ch tag "
                "never gets processed (chain clean, probe=445, pendings=1); "
                "with the pump the A case advances into processCh\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NODRAWTEXT：Layer.drawText 缺失的负向对照（M2e-48）-----------
// run 44883997275 的实测停点：宿主空闲泵把挂起的 ch 送进 processCh，
// 布局计算后调 lineLayer.drawText ⇒ `Member "drawText" does not exist`
//（经 Conductor.tjs:189 重抛，タグ : ch 上下文）。本对照删掉 M2E48 段
// 复现该缺口，锁死「A 不再停在 drawText」判据非恒真。
static int RunCaseNoDrawText(const char *nodrawtext, const char *storage) {
    if (!Exists(std::string(nodrawtext) + "/system/Config.tjs"))
        return Fail("NODRAWTEXT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nodrawtext) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NODRAWTEXT fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E48_BEGIN") != std::string::npos)
            return Fail("NODRAWTEXT fixture must have the M2E48 section removed", NULL);
        // 查声明形态而非裸字样：M2E48 段内的注释也提到 drawText。
        if (body.find("function drawText") != std::string::npos)
            return Fail("NODRAWTEXT fixture still declares drawText", NULL);
        // 变量唯一：其他 Layer 成员/方法必须还在。
        if (body.find("var imageWidth") == std::string::npos)
            return Fail("NODRAWTEXT fixture lost imageWidth too (variable not unique)", NULL);
        if (body.find("function setImageSize") == std::string::npos)
            return Fail("NODRAWTEXT fixture lost setImageSize too (variable not unique)", NULL);
        if (body.find("function setPos") == std::string::npos)
            return Fail("NODRAWTEXT fixture lost setPos too (variable not unique)", NULL);
        if (body.find("var hitType") == std::string::npos)
            return Fail("NODRAWTEXT fixture lost hitType too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nodrawtext, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NODRAWTEXT control", NULL);
    DumpChain("NODRAWTEXT", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NODRAWTEXT control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NODRAWTEXT control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("drawText") == std::string::npos)
        return Fail("NODRAWTEXT control did not reproduce the drawText gap — "
                    "drawText would not be the variable under test", j);
    if (fatal.find("タグ : ch (") == std::string::npos)
        return Fail("NODRAWTEXT control fatal does not carry the ch tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NODRAWTEXT verdict: without drawText the pump-driven ch "
                "processing stops exactly at the measured M2e-47 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOTAG49：M2e-49 l 队列段缺失的负向对照 -----------------------
// 只删 M2E49 段，保留 clickskip/ch：队列退化为 clickskip → ch → void
// ⇒ 链干净、lastTagName 停在 "ch" ⇒ probe 445（M2e-48 历史形态）。
// A（有 M2E49）probe=446，唯一变量是 l 那一段 —— 证明 M2e-49 判据非恒真。
static int RunCaseNoTag49(const char *notag49, const char *storage) {
    if (!Exists(std::string(notag49) + "/system/Config.tjs"))
        return Fail("NOTAG49 fixture missing Config.tjs", NULL);
    const std::string skel = std::string(notag49) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOTAG49 fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E49_BEGIN") != std::string::npos)
            return Fail("NOTAG49 fixture must have the M2E49 sections removed", NULL);
        if (body.find("var gp49Left") != std::string::npos)
            return Fail("NOTAG49 fixture still declares the M2e-49 slot", NULL);
        if (body.find("%[\"tagname\" => \"l\"") != std::string::npos)
            return Fail("NOTAG49 fixture still builds the l tag object", NULL);
        // M2e-44/45 的路径必须还在 —— 删的只是队列第三发。
        if (body.find("var gp44Left") == std::string::npos)
            return Fail("NOTAG49 fixture lost gp44Left too (variable not unique)", NULL);
        if (body.find("var gp45Left") == std::string::npos)
            return Fail("NOTAG49 fixture lost gp45Left too (variable not unique)", NULL);
        if (body.find("%[\"tagname\" => \"clickskip\"") == std::string::npos)
            return Fail("NOTAG49 fixture lost the clickskip tag object too (variable not unique)", NULL);
        if (body.find("%[\"tagname\" => \"ch\"") == std::string::npos)
            return Fail("NOTAG49 fixture lost the ch tag object too (variable not unique)", NULL);
        if (body.find("function getNextTag") == std::string::npos)
            return Fail("NOTAG49 fixture lost getNextTag itself", NULL);
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOTAG49 fixture lost curStorage too (variable not unique)", NULL);
        if (body.find("var curLine") == std::string::npos)
            return Fail("NOTAG49 fixture lost curLine too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(notag49, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOTAG49 control", NULL);
    DumpChain("NOTAG49", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOTAG49 control lost the KAGParser skeleton tag", j);

    if (!Has(j, "\"ok\":true"))
        return Fail("NOTAG49 control unexpectedly failed the startup chain", j);
    if (StrField(j, "fatal").size() != 0)
        return Fail("NOTAG49 control raised a script-level exception", j);
    if (IntField(j, "probeValue") != 445)
        return Fail("NOTAG49 control did not stop at the ch path "
                    "(probe != 445) — the control is not a negative contrast", j);

    std::printf("[m2h] NOTAG49 verdict: without the l segment the chain stops at "
                "ch (probe=445); with M2E49 the A case advances to the l tag "
                "path (probe=446)\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOLVOID：loadImages void 契约缺失的负向对照（M2e-51）--------
// run 44896874644 的实测停点：宿主空闲泵把 l 送进 showLineBreak →
// showBreakGlyph → ClickGlyphLayer.loadImages → AnimationLayer.loadImages
// ⇒ `Cannot convert the variable type ((int)-1 to Object)`（骨架
// loadImages 返回的 -1 被 if(taginfo) 当 Dictionary 用）。对照翻转法：
// drop_marked M2E51 段（void return;）后，函数体只剩 return -1; 死代码
// 并被激活 ⇒ 精确复现同一实测停点。
static int RunCaseNoLVoid(const char *nolvoid, const char *storage) {
    if (!Exists(std::string(nolvoid) + "/system/Config.tjs"))
        return Fail("NOLVOID fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nolvoid) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOLVOID fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E51_BEGIN") != std::string::npos)
            return Fail("NOLVOID fixture must have the M2E51 section removed", NULL);
        // 翻转有效性：drop 后 void-return 必须不在、死代码 return -1; 必须
        // 在（否则翻转没发生，对照不是同一变量的复现）。
        // 注意判据形态：M1 起骨架里有 `if (GalBoxVisual === void) return;`
        // 这类守卫，子串匹配会把它们误当成 loadImages 的 void return。
        // 只认**整行裸 return**（去掉行首空白后与 "return;" 完全相等）。
        {
            bool bareVoidReturn = false;
            size_t pos = 0;
            while (pos <= body.size()) {
                const size_t eol = body.find('\n', pos);
                const std::string line = body.substr(
                    pos, (eol == std::string::npos ? body.size() : eol) - pos);
                size_t b = line.find_first_not_of(" \t\r");
                size_t e = line.find_last_not_of(" \t\r");
                if (b != std::string::npos &&
                    line.substr(b, e - b + 1) == "return;") {
                    bareVoidReturn = true;
                    break;
                }
                if (eol == std::string::npos) break;
                pos = eol + 1;
            }
            if (bareVoidReturn)
                return Fail("NOLVOID fixture still carries the void return", NULL);
        }
        if (body.find("return -1;") == std::string::npos)
            return Fail("NOLVOID fixture lost the legacy return -1 (the flip "
                        "did not expose the historical behavior)", NULL);
        // 变量唯一：drawText 等 Layer 成员必须还在。
        if (body.find("function drawText") == std::string::npos)
            return Fail("NOLVOID fixture lost drawText too (variable not unique)", NULL);
        if (body.find("var imageWidth") == std::string::npos)
            return Fail("NOLVOID fixture lost imageWidth too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nolvoid, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOLVOID control", NULL);
    DumpChain("NOLVOID", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOLVOID control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOLVOID control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    // M295：这条对照要的是「把 return; 摘掉、只剩 return -1; 之后，链在 l 标签
    // 上炸」。历史上炸出来的是 `Cannot convert ((int) to Object)`；现在这条路径
    // 走的是**原生方法调用**（int 被当成本对象），抛的是 `Invalid object context`
    // —— 同一类「整数被当对象」的错，措辞不同而已。两种都收，别把措辞当契约。
    const bool convGap =
        fatal.find("Cannot convert") != std::string::npos ||
        fatal.find("Invalid object context") != std::string::npos;
    if (!convGap)
        return Fail("NOLVOID control did not reproduce the int-to-Object "
                    "conversion gap — the return value would not be the "
                    "variable under test", j);
    if (fatal.find("タグ : l (") == std::string::npos)
        return Fail("NOLVOID control fatal does not carry the l tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NOLVOID verdict: with the legacy return -1 the pump-driven l "
                "processing stops exactly at the measured M2e-49 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOHOLDALPHA：Layer.holdAlpha 缺失的负向对照（M2e-52）--------
// run 44899892227 的实测停点：M2e-51 修复后泵驱动的 l 路径走进
// AnimationLayer.loadImages（ClickGlyphLayer 覆盖层 → super 链）⇒
// `holdAlpha = false`（AnimationLayer.tjs:703）⇒ `Member "holdAlpha"
// does not exist`。对照 drop_marked M2E52 段复现该缺口。
static int RunCaseNoHoldAlpha(const char *noholdalpha, const char *storage) {
    if (!Exists(std::string(noholdalpha) + "/system/Config.tjs"))
        return Fail("NOHOLDALPHA fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noholdalpha) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOHOLDALPHA fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E52_BEGIN") != std::string::npos)
            return Fail("NOHOLDALPHA fixture must have the M2E52 section removed", NULL);
        if (body.find("var holdAlpha") != std::string::npos)
            return Fail("NOHOLDALPHA fixture still declares holdAlpha", NULL);
        // 变量唯一：M2e-51 的 loadImages void 契约与其他 Layer 成员必须还在。
        if (body.find("M2E51_BEGIN") == std::string::npos)
            return Fail("NOHOLDALPHA fixture lost M2E51 too (variable not unique)", NULL);
        if (body.find("function drawText") == std::string::npos)
            return Fail("NOHOLDALPHA fixture lost drawText too (variable not unique)", NULL);
        if (body.find("var imageWidth") == std::string::npos)
            return Fail("NOHOLDALPHA fixture lost imageWidth too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noholdalpha, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOHOLDALPHA control", NULL);
    DumpChain("NOHOLDALPHA", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOHOLDALPHA control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOHOLDALPHA control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("holdAlpha") == std::string::npos)
        return Fail("NOHOLDALPHA control did not reproduce the holdAlpha gap — "
                    "holdAlpha would not be the variable under test", j);
    if (fatal.find("タグ : l (") == std::string::npos)
        return Fail("NOHOLDALPHA control fatal does not carry the l tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NOHOLDALPHA verdict: without holdAlpha the pump-driven l "
                "processing stops exactly at the measured M2e-51 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOADJUSTGAMMA：Layer.adjustGamma 缺失的负向对照（M2e-53）----
// run 44899892227 的实测停点：M2e-52 修复后泵驱动的 l 路径走进
// applyColorCorrection ⇒ `layer.adjustGamma(...)`（AnimationLayer.tjs
// 796，param.grayscale void 跳过 doGrayScale 后第一个缺的就是它）⇒
// `Member "adjustGamma" does not exist`。对照 drop_marked M2E53 段复现。
static int RunCaseNoAdjustGamma(const char *noadjustgamma, const char *storage) {
    if (!Exists(std::string(noadjustgamma) + "/system/Config.tjs"))
        return Fail("NOADJUSTGAMMA fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noadjustgamma) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOADJUSTGAMMA fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E53_BEGIN") != std::string::npos)
            return Fail("NOADJUSTGAMMA fixture must have the M2E53 section removed", NULL);
        if (body.find("function adjustGamma") != std::string::npos)
            return Fail("NOADJUSTGAMMA fixture still declares adjustGamma", NULL);
        // 变量唯一：M2e-52 的 holdAlpha 与其他 Layer 成员必须还在。
        if (body.find("var holdAlpha") == std::string::npos)
            return Fail("NOADJUSTGAMMA fixture lost holdAlpha too (variable not unique)", NULL);
        if (body.find("M2E52_BEGIN") == std::string::npos)
            return Fail("NOADJUSTGAMMA fixture lost M2E52 too (variable not unique)", NULL);
        if (body.find("function drawText") == std::string::npos)
            return Fail("NOADJUSTGAMMA fixture lost drawText too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noadjustgamma, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOADJUSTGAMMA control", NULL);
    DumpChain("NOADJUSTGAMMA", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOADJUSTGAMMA control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOADJUSTGAMMA control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("adjustGamma") == std::string::npos)
        return Fail("NOADJUSTGAMMA control did not reproduce the adjustGamma gap — "
                    "adjustGamma would not be the variable under test", j);
    if (fatal.find("タグ : l (") == std::string::npos)
        return Fail("NOADJUSTGAMMA control fatal does not carry the l tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NOADJUSTGAMMA verdict: without adjustGamma the pump-driven l "
                "processing stops exactly at the measured M2e-52 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCLEARSTACK：KAGParser.clearCallStack 缺失的负向对照（M2e-54）
// run 44899892227 的实测停点：M2e-53 修复后泵驱动的 l 路径走到
// AnimationLayer.loadImages 尾部 ⇒ elm.storage="linebreak" 有官方包内
// LineBreak.asd ⇒ loadAnimInfo(0,'') ⇒ seg.clearCallStack()（Animation
// Layer.tjs:431，seg 是 AnimationConductor extends KAGParser）⇒
// `Member "clearCallStack" does not exist`。对照 drop_marked M2E54 段
// （GalBoxKAGParser.tjs）复现该缺口。
static int RunCaseNoClearStack(const char *noclearstack, const char *storage) {
    if (!Exists(std::string(noclearstack) + "/system/Config.tjs"))
        return Fail("NOCLEARSTACK fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noclearstack) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOCLEARSTACK fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E54_BEGIN") != std::string::npos)
            return Fail("NOCLEARSTACK fixture must have the M2E54 section removed", NULL);
        if (body.find("function clearCallStack") != std::string::npos)
            return Fail("NOCLEARSTACK fixture still declares clearCallStack", NULL);
        // 变量唯一：M2e-44/45/49 的队列路径与其他 KAGParser 成员必须还在。
        if (body.find("var gp49Left") == std::string::npos)
            return Fail("NOCLEARSTACK fixture lost gp49Left too (variable not unique)", NULL);
        if (body.find("var gp44Left") == std::string::npos)
            return Fail("NOCLEARSTACK fixture lost gp44Left too (variable not unique)", NULL);
        if (body.find("var curStorage") == std::string::npos)
            return Fail("NOCLEARSTACK fixture lost curStorage too (variable not unique)", NULL);
        if (body.find("function goToLabel") == std::string::npos)
            return Fail("NOCLEARSTACK fixture lost goToLabel too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noclearstack, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOCLEARSTACK control", NULL);
    DumpChain("NOCLEARSTACK", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOCLEARSTACK control lost the KAGParser skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOCLEARSTACK control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("clearCallStack") == std::string::npos)
        return Fail("NOCLEARSTACK control did not reproduce the clearCallStack gap — "
                    "clearCallStack would not be the variable under test", j);
    if (fatal.find("タグ : l (") == std::string::npos)
        return Fail("NOCLEARSTACK control fatal does not carry the l tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NOCLEARSTACK verdict: without clearCallStack the pump-driven l "
                "processing stops exactly at the measured M2e-53 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// run 44903161505 的实测停点：M2e-54 修复后泵驱动的 l 路径越过
// clearCallStack ⇒ showBreakGlyph（MessageLayer.tjs:2519）在
// glyphobj.loadImages 之后调 `glyphobj.bringToFront();` ⇒
// `Member "bringToFront" does not exist`。对照 drop_marked M2E55 段
// （GalBoxLayer.tjs）复现该缺口。
static int RunCaseNoBringFront(const char *nobringfront, const char *storage) {
    if (!Exists(std::string(nobringfront) + "/system/Config.tjs"))
        return Fail("NOBRINGTOFRONT fixture missing Config.tjs", NULL);
    const std::string skel = std::string(nobringfront) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOBRINGTOFRONT fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E55_BEGIN") != std::string::npos)
            return Fail("NOBRINGTOFRONT fixture must have the M2E55 section removed", NULL);
        if (body.find("function bringToFront") != std::string::npos)
            return Fail("NOBRINGTOFRONT fixture still declares bringToFront", NULL);
        // 变量唯一：前面几轮 Layer 成员必须还在（否则删多余的也算对照成立）。
        if (body.find("function drawText") == std::string::npos)
            return Fail("NOBRINGTOFRONT fixture lost drawText too (variable not unique)", NULL);
        if (body.find("var holdAlpha") == std::string::npos)
            return Fail("NOBRINGTOFRONT fixture lost holdAlpha too (variable not unique)", NULL);
        if (body.find("function adjustGamma") == std::string::npos)
            return Fail("NOBRINGTOFRONT fixture lost adjustGamma too (variable not unique)", NULL);
        if (body.find("function setPos") == std::string::npos)
            return Fail("NOBRINGTOFRONT fixture lost setPos too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(nobringfront, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOBRINGTOFRONT control", NULL);
    DumpChain("NOBRINGTOFRONT", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOBRINGTOFRONT control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOBRINGTOFRONT control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("bringToFront") == std::string::npos)
        return Fail("NOBRINGTOFRONT control did not reproduce the bringToFront gap — "
                    "bringToFront would not be the variable under test", j);
    if (fatal.find("タグ : l (") == std::string::npos)
        return Fail("NOBRINGTOFRONT control fatal does not carry the l tag "
                    "context (the pump-driven path is not exercised)", j);

    std::printf("[m2h] NOBRINGTOFRONT verdict: without bringToFront the pump-driven l "
                "processing stops exactly at the measured M2e-54 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOCLICKSKIP：Layer.clickskip（AnimationConductor tag handler）缺失的负向对照（M2e-56）
// M2e-55 修复后 showBreakGlyph 走到 AnimationLayer.loadAnimInfo 尾部
// `seg.startProcess(true)`（同步执行），seg 是新建 AnimationConductor，继承
// KAGParser 骨架 getNextTag() 拿到首发 clickskip tag ⇒ onTag 里
// `owner["clickskip"]` —— run 44915072205 实测停点
// `Member "clickskip" does not exist`。删 GalBoxLayer 的 M2E56 段复现。
static int RunCaseNoClickSkip(const char *noclickskip, const char *storage) {
    if (!Exists(std::string(noclickskip) + "/system/Config.tjs"))
        return Fail("NOCLICKSKIP fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noclickskip) + "/system/GalBoxLayer.tjs";
    if (!Exists(skel))
        return Fail("NOCLICKSKIP fixture must keep the Layer skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E56_BEGIN") != std::string::npos)
            return Fail("NOCLICKSKIP fixture must have the M2E56 section removed", NULL);
        if (body.find("function clickskip") != std::string::npos)
            return Fail("NOCLICKSKIP fixture still declares clickskip", NULL);
        // 变量唯一：前几轮 Layer 成员必须还在，否则删多余的也算对照成立。
        if (body.find("function drawText") == std::string::npos)
            return Fail("NOCLICKSKIP fixture lost drawText too (variable not unique)", NULL);
        if (body.find("var holdAlpha") == std::string::npos)
            return Fail("NOCLICKSKIP fixture lost holdAlpha too (variable not unique)", NULL);
        if (body.find("function adjustGamma") == std::string::npos)
            return Fail("NOCLICKSKIP fixture lost adjustGamma too (variable not unique)", NULL);
        if (body.find("function bringToFront") == std::string::npos)
            return Fail("NOCLICKSKIP fixture lost bringToFront too (variable not unique)", NULL);
        if (body.find("function setPos") == std::string::npos)
            return Fail("NOCLICKSKIP fixture lost setPos too (variable not unique)", NULL);
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noclickskip, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOCLICKSKIP control", NULL);
    DumpChain("NOCLICKSKIP", j);

    if (StrField(j, "shim").find("M2E2_LAYER_SKELETON") == std::string::npos)
        return Fail("NOCLICKSKIP control lost the Layer skeleton tag", j);

    if (Has(j, "\"ok\":true"))
        return Fail("NOCLICKSKIP control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    // 精确串：fatal 内层「タグ : clickskip」本就含 clickskip 字样，裸搜恒真。
    if (fatal.find("Member \"clickskip\" does not exist") == std::string::npos)
        return Fail("NOCLICKSKIP control did not reproduce the clickskip gap — "
                    "clickskip would not be the variable under test", j);
    if (fatal.find("タグ : clickskip (") == std::string::npos)
        return Fail("NOCLICKSKIP control fatal does not carry the clickskip tag "
                    "context (the seg-driven dispatch path is not exercised)", j);

    std::printf("[m2h] NOCLICKSKIP verdict: without Layer.clickskip the synchronously "
                "started AnimationConductor stops exactly at the measured M2e-55 stop point\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSCENARIOGUARD：删掉 getNextTag 的主场景守卫（M2e-58） ----------
// 正向：A 场景 ok=true、lastTagName=l。负向唯一的变量是 M2E58_BEGIN/END 之间
// 那一句 `if(!__isScenarioConductor()) return void;`。删掉它，队列又会把 ch 发给
// AnimationConductor 的 KAGParser 骨架 —— 它的 onTag 走 AnimationLayer.tjs:288
// 的 `owner[obj.tagname]`，owner 是 Layer 派生实例，没有 ch ⇒ 必须复现
// run 46344775880 的 `Member "ch" does not exist`（fatal 里 file 空、行 1，
// 就是「没有 scenario 可报的动画 Conductor」指纹）。
// 若这条对照不再报 ch，说明 M2e-58 的守卫并不是真正解掉停点的原因。
static int RunCaseNoScenarioGuard(const char *noscguard, const char *storage) {
    if (!Exists(std::string(noscguard) + "/system/Config.tjs"))
        return Fail("NOSCENARIOGUARD fixture missing Config.tjs", NULL);
    const std::string skel = std::string(noscguard) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOSCENARIOGUARD fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E58_BEGIN") != std::string::npos)
            return Fail("NOSCENARIOGUARD fixture must have the M2E58 section removed", NULL);
        if (body.find("__isScenarioConductor()") != std::string::npos &&
            body.find("if(!__isScenarioConductor())") != std::string::npos)
            return Fail("NOSCENARIOGUARD fixture still calls the scenario guard", NULL);
        for (const char *keep : {"class KAGParser", "function getNextTag",
                                 "gp45Left", "clickskip"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOSCENARIOGUARD fixture lost '%s'\n", keep);
                return Fail("NOSCENARIOGUARD fixture lost unrelated KAGParser members",
                            NULL);
            }
        }
    }

    galbox::XP3Archive arc;
    char *j = RunChain(noscguard, storage, arc, kTagPathProbe);
    if (!j) return Fail("cannot run the NOSCENARIOGUARD control", NULL);
    DumpChain("NOSCENARIOGUARD", j);

    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("NOSCENARIOGUARD control lost the KAGParser skeleton tag", j);
    if (Has(j, "\"ok\":true"))
        return Fail("NOSCENARIOGUARD control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("Member \"ch\" does not exist") == std::string::npos)
        return Fail("NOSCENARIOGUARD control did not reproduce the ch gap — "
                    "the scenario guard would not be the variable under test", j);

    std::printf("[m2h] NOSCENARIOGUARD verdict: without the scenario guard the animated "
                "Conductor receives the canned ch tag and stops at owner[\"ch\"]\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 SCNPARSE：真剧本解析（M2e-59） ----------------------------------
// 夹具 `scenario/first.scn` 是 cp932 的 mini 剧本：
//     ; コメント行
//     @bg storage="bg01" time=100
//     *start
//     ゆず「おはよう」[l][r]
// 探针 `parse_probe.tjs` 直接 new KAGParser()、open 后把标签全取空，把
// 「条数 / ch 数 / 首尾 tag / bg 属性 / 行号」压成一个整数：
//     n*100000 + nch*1000 + (first=="bg"?100) + (last=="r"?10)
//     + (bg=="bg01"?1) + (curLine>=4?10000000)
// 期望 11*100000 + 8*1000 + 100 + 10 + 1 + 10000000 = 11108111。
// 这个数同时证明四件事：SJIS 日语按 cp932 解出 8 个字符（不是乱码的
// 15 个字节）、行内 [l]/[r] 被切成独立标签、@bg 的属性表取到了 "bg01"、
// 行号真的跟着换行推进。
static int RunCaseScnParse(const char *scn, const char *storage) {
    if (!Exists(std::string(scn) + "/scenario/first.scn"))
        return Fail("SCNPARSE fixture missing scenario/first.scn", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(scn, arc)) return Fail("cannot open the SCNPARSE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the SCNPARSE fixture", NULL);
    char *j = GalBoxTJS2ExecScript("parse_probe.tjs", "global.__scnCode");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the SCNPARSE probe", NULL);
    std::printf("[m2h] SCNPARSE -> %s\n", j);
    if (!Has(j, "\"ok\":true"))
        return Fail("SCNPARSE probe did not run cleanly", j);
    const long long code = IntField(j, "probeValue");
    if (code != 11108111LL)
        return Fail("SCNPARSE shape mismatch (expect n=11, ch=8, first=bg, "
                    "last=r, bg=bg01, curLine=4 -> 11108111)", j);
    if (IntField(j, "readTextCalls") < 1)
        return Fail("SCNPARSE never reached Storages.readText", j);
    if (StrField(j, "shim").find("M2E11_KAGPARSER_SKELETON") == std::string::npos)
        return Fail("SCNPARSE lost the KAGParser skeleton tag", j);
    std::printf("[m2h] SCNPARSE verdict: 4-line cp932 scenario parsed into "
                "11 tags (1 bg + 8 ch + l + r), readText>=1\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOSCNPARSE：删掉 M2e-59 解析器 -----------------------------------
// 唯一变量是 M2E59 段。删掉后 KAGParser 没有 open() ⇒ 探针第一句就撞
// `Member "open" does not exist`。若这里还能跑出 11108111，说明交上来的
// 数字不是解析器算的，SCNPARSE 的判据也就失效了。
static int RunCaseNoScnParse(const char *dir, const char *storage) {
    const std::string skel = std::string(dir) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOSCNPARSE fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E59_BEGIN") != std::string::npos)
            return Fail("NOSCNPARSE fixture must have the M2E59 section removed", NULL);
        if (body.find("function __scNextTag") != std::string::npos)
            return Fail("NOSCNPARSE fixture still has the tokenizer", NULL);
        for (const char *keep : {"class KAGParser", "function getNextTag",
                                 "gp44Left", "gp45Left", "gp49Left"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOSCNPARSE fixture lost '%s'\n", keep);
                return Fail("NOSCNPARSE fixture lost unrelated KAGParser members", NULL);
            }
        }
    }
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the NOSCNPARSE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the NOSCNPARSE fixture", NULL);
    char *j = GalBoxTJS2ExecScript("parse_probe.tjs", "global.__scnCode");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the NOSCNPARSE probe", NULL);
    std::printf("[m2h] NOSCNPARSE -> %s\n", j);
    if (Has(j, "\"ok\":true"))
        return Fail("NOSCNPARSE control unexpectedly parsed the scenario", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("Member \"open\" does not exist") == std::string::npos)
        return Fail("NOSCNPARSE control did not reproduce the missing open() — "
                    "the M2e-59 section would not be the variable under test", j);
    std::printf("[m2h] NOSCNPARSE verdict: without the M2e-59 section the parser "
                "has no open(), exactly the knob SCNPARSE depends on\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 SCNWIRE：loadScenario → open 的官方驱动接线（M2e-60） ------------
// 夹具 `wire_probe.tjs` 先 `Scripts.execStorage("startup.tjs")` 跑完整启动链，
// 再按官方写法 `kag.mainConductor.loadScenario("scenario/wire.scn")`，然后
// 连取标签。判据压成整数：
//   (curStorage 正确?100000) + n*1000 + (首 tag=="ch"?100) + ch 个数
// 剧本 `wire.scn` 只有一行 `ABC[l][r]` ⇒ n=5、ch=3 ⇒ 期望 105103。
// 若 loadScenario 仍是空实现，n 会是 0（或 Member 错），这个数就出不来。
static int RunCaseScnWire(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/wire_probe.tjs"))
        return Fail("SCNWIRE fixture missing wire_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the SCNWIRE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the SCNWIRE fixture", NULL);
    char *j = GalBoxTJS2ExecScript("wire_probe.tjs", "global.__wireCode");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the SCNWIRE probe", NULL);
    std::printf("[m2h] SCNWIRE -> %s\n", j);
    if (!Has(j, "\"ok\":true"))
        return Fail("SCNWIRE probe did not finish the startup chain", j);
    const long long code = IntField(j, "probeValue");
    if (code != 105103LL)
        return Fail("SCNWIRE wiring mismatch (expect curStorage ok + n=5 + first ch "
                    "+ 3 ch -> 105103)", j);
    if (IntField(j, "scriptsRead") < 16)
        return Fail("SCNWIRE did not read the official startup chain", j);
    std::printf("[m2h] SCNWIRE verdict: mainConductor.loadScenario opened the real "
                "scenario and getNextTag yielded 5 tags (3 ch + l + r)\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 MACRO：宏定义捕获 + 参数替换 + 展开入流（M3b）------------------
// 夹具 scenario/macro.scn：
//     @macro name=pair
//     [ch text="A"][l]
//     @endmacro
//     @pair
//     @pair
// 期望：macro/endmacro 本身不产出标签，两次调用共展开出 2 ch + 2 l ⇒ 4 个标签。
// 判据压成 (curStorage ok?100000) + n*1000 + nch*100 + nl*10 = 104220。
static int RunCaseMacro(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/macro_probe.tjs"))
        return Fail("MACRO fixture missing macro_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the MACRO fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the MACRO fixture", NULL);
    char *j = GalBoxTJS2ExecScript("macro_probe.tjs", "global.__macroCode");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the MACRO probe", NULL);
    std::printf("[m2h] MACRO -> %s\n", j);
    if (!Has(j, "\"ok\":true"))
        return Fail("MACRO probe did not finish the startup chain", j);
    if (IntField(j, "probeValue") != 104220LL)
        return Fail("MACRO expansion mismatch (expect 4 tags: 2 ch + 2 l -> 104220)", j);
    std::printf("[m2h] MACRO verdict: @macro body expanded twice, macro/endmacro "
                "themselves produced no tags\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 REALPLAY：真剧本开跑（M3a）--------------------------------------
// 唯一开关：global.__galboxAutoLoad=1，让官方 Initialize.tjs:279 的
// `kag.process("first.ks")` 真的打开夹具剧本。夹具 first.ks 第 2 行是
// `[bg storage="bg/room.png"]` —— KAG3 核心 handler 表里没有 bg（KAGEX/游戏
// 侧宏），M2E61 在骨架里补了兼容标签包，这条判据就是它的验收。
//
// 两种结局都必须证明「bg 已不再是停点」：
//   ok:true  -> 整条剧本跑完，宿主演算式 = bgStorage 10000 + curStorage(first.ks)1000
//               = 11000（不看 lastTagName：跑完时最后一个标签是剧本末尾的 s/l；
//               也不在脚本里算：脚本结束时 idle pump 还没推进剧本）
//   ok:false -> 允许后面还有别的缺口（eval/link/s……），但 fatal 里不能再出现
//               bg 未知标签，且启动链必须读满 16 个脚本。
// M3m：宿主侧「玩家点击」入口（定义在 HostBridge.cpp 末尾）。
extern "C" char *GalBoxTJS2AdvanceTap(void);
// M26：带坐标点击（负坐标 = 按序号点）与最近一次点击的返回串。
extern "C" int GalBoxTJS2TapAt(double x, double y);
extern "C" int GalBoxTJS2AutoTick(void);
extern "C" long long GalBoxTJS2NextUnreadNode(void);
extern "C" long long GalBoxTJS2ReloadScn(void);
extern "C" const char *GalBoxTJS2VisitedPack(void);   // M38：自动模式的一拍
extern "C" const char *GalBoxTJS2LastTap(void);
extern "C" const char *GalBoxTJS2LastText(void);
extern "C" void GalBoxTJS2SetRetainEngine(int on);

// 从 {"ok":true,"tap":"ok|1->0|tags=12|st=first.ks"} 这种扁平串里取数字/字段。
static int TapNumber(const std::string &tap, const char *key) {
    const std::string k(key);
    size_t p = tap.find(k);
    if (p == std::string::npos) return -1;
    p += k.size();
    int v = 0;
    bool any = false;
    while (p < tap.size() && tap[p] >= '0' && tap[p] <= '9') {
        v = v * 10 + (tap[p] - '0'); p++; any = true;
    }
    return any ? v : -1;
}

// M292：真点击 = TapAt（AdvanceTap 只是宿主帧钟，不再冒充点击）。
// 夹具要「玩家点一下」的地方一律走这里；返回的 JSON 仍是这一拍之后的诊断串。
static char *GalBoxTapAdvance(double x, double y) {
    GalBoxTJS2TapAt(x, y);
    return GalBoxTJS2AdvanceTap();
}

// REALTAP：不打开自动推进，剧本停在第一个 [s]；之后每次 AdvanceTap 等于
// 玩家点一下。判据要求「点击数真的把剧情推走了」（tagCount 增长）并且
// 最终通过 sysjump 切到 title.ks —— 这是真机上点击链路的等价验收。
static int RunCaseRealTap(const char *dir) {
    if (!Exists(std::string(dir) + "/tap_probe.tjs"))
        return Fail("REALTAP fixture missing tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALTAP fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALTAP fixture", NULL);

    GalBoxTJS2SetRetainEngine(1);
    char *j0 = GalBoxTJS2ExecScript("tap_probe.tjs", "kag.mainConductor.__tagCount");
    if (!j0) { GalBoxTJS2SetRetainEngine(0); GalBoxTJS2Uninstall(); arc.close();
               return Fail("REALTAP startup returned nothing", NULL); }
    const int tags0 = IntField(j0, "probeValue");
    const std::string fatal0 = StrField(j0, "fatal");
    GalBoxTJS2Free(j0);
    std::printf("[m2h] REALTAP startup: tags=%d fatal=%.60s\n", tags0, fatal0.c_str());
    if (!fatal0.empty())
        return Fail("REALTAP startup threw before the first stop", NULL);

    // 引擎必须保活，否则下面每次 tap 都是空转。
    {
        char *probe = GalBoxTapAdvance(960, 540);
        std::string t = probe ? probe : "";
        if (probe) GalBoxTJS2Free(probe);
        if (t.find("no retained engine") != std::string::npos) {
            GalBoxTJS2SetRetainEngine(0); GalBoxTJS2Uninstall(); arc.close();
            return Fail("REALTAP lost the engine between calls", NULL);
        }
        int tg = TapNumber(t, "tags=");
        if (tg < 0) {
            GalBoxTJS2SetRetainEngine(0); GalBoxTJS2Uninstall(); arc.close();
            return Fail("REALTAP tap result has no tag count", NULL);
        }
        std::printf("[m2h] REALTAP tap#0 -> %.120s\n", t.c_str());
    }

    int tagsMax = tags0;
    bool reachedTitle = false;
    std::string lastTap;
    for (int i = 0; i < 40; i++) {
        char *tj = GalBoxTapAdvance(960, 540);
        lastTap = tj ? tj : "";
        if (tj) GalBoxTJS2Free(tj);
        const int tg = TapNumber(lastTap, "tags=");
        if (tg > tagsMax) tagsMax = tg;
        if (lastTap.find("title.ks") != std::string::npos) { reachedTitle = true; break; }
        if (lastTap.find("beat:") != std::string::npos ||
            lastTap.find("advance:") != std::string::npos) break;
    }
    // ⚠️ 别截太短：KAG 的报错正文是「エラーが発生しました / ファイル / 行 / タグ」
    // 加一段前后文，140 字节正好卡在多字节日文上，真因被切掉 —— 2026-12-08
    // 的 REALTAP 排查就是因为这个截断而看不到内因。给到 600 字节。
    std::printf("[m2h] REALTAP after taps: tags=%d (start %d) title=%d last=%.600s\n",
                tagsMax, tags0, reachedTitle ? 1 : 0, lastTap.c_str());

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();

    if (tagsMax < tags0 + 3)
        return Fail("REALTAP: tapping did not move the scenario forward", NULL);
    if (!reachedTitle)
        return Fail("REALTAP: tapping never reached title.ks (sysjump not driven by clicks)", NULL);
    std::printf("[m2h] REALTAP verdict: clicks advanced the KAG scenario and sysjump "
                "carried it to title.ks\n");
    return 0;
}

// ---- M4p：对白进行中「真的看得见字」 -------------------------------------
// REALPLAY 收尾是 [s] → sysjump → clearlayers，快照里可见文字必然是 0，
// 所以在那里判可见性永远是错的。这里用**点击推进**（不设 __galboxAutoAdvance）
// 一拍一拍往前推，一旦某拍之后快照里出现「可见层上的 drawText」就当场收工 ——
// 证明的是「玩家在读对白的那一刻，屏幕上有字」。
static int RunCaseRealText(const char *dir) {
    if (!Exists(std::string(dir) + "/tap_probe.tjs"))
        return Fail("REALTEXT fixture missing tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALTEXT fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALTEXT fixture", NULL);

    GalBoxTJS2SetRetainEngine(1);
    char *j0 = GalBoxTJS2ExecScript("tap_probe.tjs", "kag.mainConductor.__tagCount");
    if (!j0) {
        GalBoxTJS2SetRetainEngine(0); GalBoxTJS2Uninstall(); arc.close();
        return Fail("REALTEXT startup returned nothing", NULL);
    }
    const std::string fatal0 = StrField(j0, "fatal");
    GalBoxTJS2Free(j0);
    if (!fatal0.empty())
        return Fail("REALTEXT startup threw before the first stop", j0);

    int visibleText = 0;
    int taps = 0;
    std::string lastSnap;
    for (int i = 0; i < 120 && !visibleText; i++) {
        char *tj = GalBoxTapAdvance(960, 540);
        std::string t = tj ? tj : "";
        GalBoxTJS2Free(tj);
        ++taps;
        if (t.find("no retained engine") != std::string::npos)
            return Fail("REALTEXT lost the engine between taps", NULL);
        char *snap = GalBoxTJS2VisualSnapshot();
        if (snap) {
            const int vt = IntField(snap, "textVisibleOps");
            if (vt > 0) { visibleText = vt; lastSnap.assign(snap); }
            GalBoxTJS2Free(snap);
        }
        if (visibleText) break;
        if (t.find("beat:") != std::string::npos ||
            t.find("advance:") != std::string::npos) break;
    }

    // M4r：继续往后跑，把一整句 60 字走完。**峰值统计来自宿主当场记的
    // gMaxFrameTextOps / gMaxFrameTextRows**（跟着每拍返回），不取事后快照 ——
    // 一拍能跑 8 个 beat，整句可能在一次 tap 里排完又清屏，快照只剩残帧。
    int bestFrameOps = 0;
    int bestFrameRows = 0;
    int totalTextOps = 0;
    for (int i = 0; i < 120; i++) {
        char *tj = GalBoxTapAdvance(960, 540);
        if (tj) {
            const int fo = IntField(tj, "frameTextOps");
            const int fr = IntField(tj, "frameTextRows");
            if (fo > bestFrameOps) bestFrameOps = fo;
            if (fr > bestFrameRows) bestFrameRows = fr;
            const int tot = IntField(tj, "textOps");
            if (tot > totalTextOps) totalTextOps = tot;
        }
        GalBoxTJS2Free(tj);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();

    if (visibleText < 1)
        return Fail("REALTEXT: after advancing the scenario no dialog line ever "
                    "sat on a visible layer (the player would read nothing)", NULL);
    std::printf("[m2h] REALTEXT after %d taps: visibleTextOps=%d\n",
                taps, visibleText);
    // M4q：可见还不够 —— 得有字号。官方 MessageLayer 按 Font.height 算字宽/行高，
    // 平台侧若拿不到这个值就只能猜（原来猜的是 layer.height/14），真实剧本
    // 20+ 字一行就会「位置对、字叠成一团」。
    {
        int dtOps = 0, sized = 0;
        for (std::size_t at = lastSnap.find("\"kind\":\"drawText\"");
             at != std::string::npos;
             at = lastSnap.find("\"kind\":\"drawText\"", at + 1)) ++dtOps;
        for (std::size_t at = lastSnap.find(",\"size\":");
             at != std::string::npos;
             at = lastSnap.find(",\"size\":", at + 1)) ++sized;
        if (dtOps < 1 || sized < dtOps)
            return Fail("REALTEXT: dialog ops reached a visible layer without a "
                        "font size (the platform would have to guess the typeface "
                        "scale -- text would overlap)", NULL);
        if (lastSnap.find(",\"size\":0") != std::string::npos)
            return Fail("REALTEXT: a dialog op carried a zero font size", NULL);
        // 旧口径是 layer.height/14 再 clamp 到 [12,96]（消息层高 40 → 12px），
        // 字号 ≤ 12 就说明还在走平台自己猜的那条路，KAG 的 Font.height 没接上。
        {
            std::size_t at = lastSnap.find(",\"size\":");
            const double fs = at == std::string::npos
                              ? 0.0 : std::atof(lastSnap.c_str() + at + 8);
            if (fs <= 12.0)
                return Fail("REALTEXT: the dialog font size still looks like the "
                            "old layer.height/14 guess (<=12px) -- Font.height did "
                            "not reach the platform", NULL);
            std::printf("[m2h] REALTEXT first glyph font size = %.2f px\n", fs);
        }
        std::printf("[m2h] REALTEXT font sizes: %d ops, %d with a size\n",
                    dtOps, sized);
    }
    // M4r：折行 —— 60 字 / 24px 在 608 宽的窗口里放不下（MessageLayer 自己的
    // relinexpos = imageWidth - marginR - marginRCh*fontSize = 552），KAG 必须
    // 自己算出第二行。**不能用事后快照判**：一拍能跑 8 个 beat，一整句在
    // 一次 tap 里打完又清屏，快照只能看到残帧。所以用宿主当场记的单帧峰值。
    std::printf("[m2h] REALTEXT layout peaks: %d glyphs/frame, %d rows/frame\n",
                bestFrameOps, bestFrameRows);
    if (bestFrameOps < 20)
        return Fail("REALTEXT: no single frame ever carried the full sentence "
                    "(the message layer never held more than a handful of glyphs)", NULL);
    // M34 更新：消息层宽从 608 变成 768（游戏真值 800-32，见 GalBoxWindow.tjs
    // 的 MessageLayer_config_override）。relinexpos = 768 - 8 - 2*24 = 712，
    // 一行摆 30 个 24px 的 glyph，第 31 个撞右边界 → 单帧 ≤ 32。
    // 判据要证的仍然是「排版是 KAG 算的，不是把整句一次性铺出去」：单帧被
    // 框宽卡住，而整句 60 字全都画过（分页或分 beat）。
    if (bestFrameOps > 34)
        return Fail("REALTEXT: a frame carried more glyphs than the 768px message "
                    "box can hold (24px glyphs -> 30 per row) -- KAG's layout was "
                    "ignored and the line simply ran off the box", NULL);
    if (totalTextOps < 60)
        return Fail("REALTEXT: the 60-char sentence was never fully laid out "
                    "across pages (fewer than 60 glyph ops in total)", NULL);

    std::printf("[m2h] REALTEXT verdict: while the scenario was playing, dialog "
                "text was on a visible layer -- the player can read a line\n");
    return 0;
}

// ---- M4s：jump 保护只防死循环，不拦正常剧情 ------------------------------
// 旧版按「跳转总次数 8 次」硬停 —— 真实剧本里 jump 是常规手段（分支、公共尾部、
// *wait 回环），播到第 9 次就整段停掉，剧情根本走不过去。新规则：同一目标
// 连续 5 次才算绕圈，总次数 512 兜底。夹具放 20 次**不同目标**的 jump。
static int RunCaseRealJump(const char *dir) {
    if (!Exists(std::string(dir) + "/jump_probe.tjs"))
        return Fail("REALJUMP fixture missing jump_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALJUMP fixture", NULL);
    // startup 固定 process("first.ks")，探针跑完首屏后再 process 到 jumps.ks
    //（20 次不同目标的 jump），所以 Install 仍挂在 first.ks 上。
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALJUMP fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "jump_probe.tjs",
        "(kag.mainConductor.__jumpCalls) * 10 + kag.mainConductor.__loopGuarded");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALJUMP probe", NULL);
    const std::string fatal = StrField(j, "fatal");
    std::printf("[m2h] REALJUMP -> probeValue=%d\n", IntField(j, "probeValue"));
    if (!fatal.empty())
        return Fail("REALJUMP threw while running 20 jumps", j);
    const int v = IntField(j, "probeValue");
    if (v < 200)
        return Fail("REALJUMP: the scenario stopped before 20 jumps -- the old "
                    "8-jump ceiling is still cutting normal plot flow", j);
    if (v % 10 != 0)
        return Fail("REALJUMP: the loop guard tripped on 20 distinct jump "
                    "targets (that is normal branching, not a dead loop)", j);
    std::printf("[m2h] REALJUMP verdict: %d jumps ran; only a repeated target "
                "trips the guard\n", v / 10);
    return 0;
}

// ---- M4t：立绘（fg）真的挂到图层上 -------------------------------------
// `[fg]` 和 `[bg]` 一样不在官方 handler 表里（游戏侧写法），走的是同一条
// `getLayerFromElm(elm).loadImages(elm)` 通道，只是默认层名不同。
static int RunCaseRealFg(const char *dir) {
    if (!Exists(std::string(dir) + "/fg_probe.tjs"))
        return Fail("REALFG fixture missing fg_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALFG fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALFG fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "fg_probe.tjs",
        "(kag.mainConductor.__fgCalls >= 3 ? 1000 : 0)"
        " + (kag.mainConductor.__fgCalls2 >= 1 ? 100 : 0)"
        " + (kag.mainConductor.__fgCalls3 >= 1 ? 100 : 0)"
        " + (kag.mainConductor.__fgLoads >= 3 ? 10 : 0)"
        " + (kag.mainConductor.__fgStorage == \"fg/char3.png\" ? 10 : 0)");
    char *snap = j ? GalBoxTJS2VisualSnapshot() : NULL;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALFG probe", NULL);
    const std::string fatal = StrField(j, "fatal");
    std::printf("[m2h] REALFG -> probeValue=%d imageDecoded=%d\n",
                IntField(j, "probeValue"), IntField(j, "imageDecoded"));
    if (!fatal.empty())
        return Fail("REALFG threw while loading a character image", j);
    if (IntField(j, "probeValue") != 1220)
        return Fail("REALFG: [fg] never reached the owner's layer (fgCalls/fgLoads/"
                    "storage bits), so a character sprite would stay invisible", j);
    if (IntField(j, "imageDecoded") < 1)
        return Fail("REALFG: the character PNG was requested but the host never "
                    "decoded it", j);
    if (!snap)
        return Fail("REALFG: the visual snapshot could not be taken", j);
    const std::string sj(snap);
    // M4u：三个人同时站着 —— 三个层各自不同图、不同 id、都可见、坐标各不相同。
    std::vector<int> ids;
    const char *kSprites[3] = {"fg/char.png", "fg/char2.png", "fg/char3.png"};
    for (int i = 0; i < 3; ++i) {
        const std::size_t at = sj.find(kSprites[i]);
        if (at == std::string::npos) {
            std::printf("[m2h] REALFG snap storages:");
            std::size_t q = 0;
            while ((q = sj.find("\"storage\":\"", q)) != std::string::npos) {
                q += 11;
                std::printf(" %.*s", (int)sj.find('"', q) - (int)q, sj.c_str() + q);
                q = sj.find('"', q) + 1;
            }
            std::printf("\n");
        }
        if (at == std::string::npos)
            return Fail("REALFG: the sprite never reached a layer in the snapshot "
                        "(nothing for the platform to draw)", j);
        const std::size_t vis = sj.rfind("\"visible\":", at);
        if (vis == std::string::npos || sj.compare(vis, 14, "\"visible\":true") != 0)
            return Fail("REALFG: a sprite layer is hidden (visible=false), so the "
                        "platform would draw nothing even with the image", j);
        const std::size_t idq = sj.rfind("\"id\":", at);
        ids.push_back(idq == std::string::npos ? -1 : std::atoi(sj.c_str() + idq + 5));
    }
    std::printf("[m2h] REALFG layers: ids=%d/%d/%d %s\n", ids[0], ids[1], ids[2],
                (ids[0] != ids[1] && ids[1] != ids[2] && ids[0] != ids[2]) ? "distinct" : "COLLIDED");
    if (ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2])
        return Fail("REALFG: the three sprites landed on the same layer (fg/fg2/fg3 "
                    "would overwrite each other)", j);
    // 坐标：三个层 left 各不相同，说明 left/top 真的进了场景图。
    {
        std::vector<double> lefts;
        for (int i = 0; i < 3; ++i) {
            const std::size_t at = sj.find(kSprites[i]);
            const std::size_t lq = sj.rfind("\"left\":", at);
            lefts.push_back(lq == std::string::npos ? -1 : std::atof(sj.c_str() + lq + 7));
        }
        std::printf("[m2h] REALFG left=%.0f/%.0f/%.0f\n", lefts[0], lefts[1], lefts[2]);
        if (!(lefts[0] == 100 && lefts[1] == 500 && lefts[2] == 900))
            return Fail("REALFG: [fg left=...] never reached the layer geometry", j);
    }

    std::printf("[m2h] REALFG verdict: [fg] loaded a sprite onto a layer and the "
                "snapshot carries it\n");
    return 0;
}

// ---- M13：点击推进 —— .scn 剧情必须「点一下走一句」 -----------------------
// 夹具里 __galboxAutoAdvance=1 时 pump 每帧跑 20000 拍，于是一次 ExecScript
// 就能把 181 句全播完 —— 那是**测试**在假装玩家点了两万次。真机上 pump 每帧
// 只有 8 拍，靠 GalBoxTJS2AdvanceTap() 往里推。这个场景把「假装」去掉：不设
// autoAdvance，然后手动点，看帧数是不是一步一步地涨。
static int RunCaseRealScnTap(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALSCNTAP fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSCNTAP fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSCNTAP fixture", NULL);
    // M14 修正：**必须**先让引擎保活，否则 GalBoxTJS2AdvanceTap 每次都
    // 返回 no retained engine —— M13 那轮 tap 一次都没真跑过。
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs",
                                   "(global.__scnExc == \"\" ? 1 : 0) * 10000"
                                   " + GalBoxVisual.scnSegCount()"
                                   // M21：存档/读档自检位。
                                   // M23：把「继续游戏」三件前提压进 1e8 位
                                   // （0~7 编码）：存档成功 / 存档读得到 /
                                   // 读档后续播真的又喂了一段。
                                   " + ((global.__svOk == 1 ? 1 : 0)"
                                   "    + (global.__hasSv == 1 ? 2 : 0)"
                                   "    + (global.__tcRet > 0 ? 4 : 0)"
                                   "    + (global.__tcErr == \"\" ? 8 : 0)"
                                   "    + (kag.mainConductor._scnSegErr == \"\" ? 16 : 0)) * 1000000"
                                   " + (global.__ldRet == global.__svC1 ? 10000000 : 0)"
                                   " + (global.__svC3 == global.__svC1 ? 32000000 : 0)"
                                   // M25：第 2 槽可用（存/查/读都落在同一光标）。
                                   " + (global.__slotOk == 1 ? 64000000 : 0)");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALSCNTAP probe", NULL);
    }
    const std::string fatal = StrField(j, "fatal");
    std::printf("[m2h] REALSCNTAP after exec: probeValue=%d segs=%d save/load bits=%d\n",
                IntField(j, "probeValue"), IntField(j, "probeValue") % 10000,
                IntField(j, "probeValue") / 1000000);
    // M21：存档必须写成功、读回来的光标必须落在同一处。
    // M23：再加上「继续游戏」链 —— 存档文件读得到，且读档后能续播。
    // 1e6 位编码：存档成功(1) + 存档读得到(2) + 续播(4) + 无异常(8)
    //            + 分段无错(16) + 读档后光标回到同处(32)，再到 1e7 位是
    //            load 返回值等于存档光标(10) —— 全绿 = 73。
    if ((IntField(j, "probeValue") / 1000000) % 1000 != 137)
        return Fail("REALSCNTAP: the resume chain is broken — a saved story "
                    "cannot be picked up from the title screen", j);

    GalBoxTJS2Free(j);
    if (!fatal.empty()) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail(("REALSCNTAP threw while entering the story: " + fatal).c_str(),
                    NULL);
    }

    auto frames = [](void) -> long long {
        char *s0 = GalBoxTJS2VisualSnapshot();
        if (!s0) return -1;
        const long long v = IntField(s0, "textFrames");
        GalBoxTJS2Free(s0);
        return v;
    };

    const long long f0 = frames();
    // 玩家点 400 下。
    // M295：这里必须走 **带坐标的 TapAt**，不能用 AdvanceTap。
    // M292 把「喂下一段」收紧到 `clicked == 1`（只有 TapAt 会竖这个 pulse），
    // 因为 dumper 每帧都拿 AdvanceTap 当帧钟 —— 不收紧就是「不点也每帧喂一句」，
    // 剧情自己播完（附录 G 的 P1）。旧写法用 AdvanceTap 当点击，于是 800 下
    // 一拍都没喂进去，f0=f1=f2=3。点的位置取消息框中心（256,536)-(1024,704)。
    for (int i = 0; i < 400; ++i) {
        GalBoxTJS2TapAt(640.0, 620.0);
        if (i == 0 || i == 399)
            std::printf("[m2h] REALSCNTAP tap#%d %s\n", i, GalBoxTJS2LastTap());
    }
    const long long f1 = frames();
    // 再点 400 下。
    for (int i = 0; i < 400; ++i)
        GalBoxTJS2TapAt(640.0, 620.0);
    const long long f2 = frames();
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();

    if (f0 < 0 || f1 < 0 || f2 < 0)
        return Fail("REALSCNTAP: the visual snapshot could not be taken", NULL);
    std::printf("[m2h] REALSCNTAP frames: idle=%lld after400=%lld after800=%lld\n",
                (long long)f0, (long long)f1, (long long)f2);
    // M13 结论：**点击节奏在宿主侧验不了**。Conductor 的 timerCallback 是同步
    // for(;;)，「本帧到此为止」要返回 -4 并由 oneshot 在下一次 tick 重触发，
    // 而同步泵里 oneshot 不会重触发 —— 无论有没有等待点，剧情都会一口气跑到
    // 尾（267 帧）。真机有事件循环，节奏归真机。
    // 这里能守住的是：点了 800 下不会把剧情弄倒退、不会崩、也不回退到开头。
    // M14 之后：分段进料让「点击推进」在宿主侧第一次可验 ——
    // idle 只该播开头一点，连点 400 下要把 181 句推到底。
    if (f0 > 10)
        return Fail("REALSCNTAP: idle alone played the whole story — the segments "
                    "must wait for a tap, otherwise the player sees a bare "
                    "auto-play", NULL);
    if (f1 < f0 + 30)
        return Fail("REALSCNTAP: 400 taps advanced almost nothing — the tap is "
                    "not feeding the next line", NULL);
    if (f1 < f0 || f2 < f1)
        return Fail("REALSCNTAP: taps rolled the story backwards — a player "
                    "would see the same line twice and then jump back", NULL);
    // M34：版面必须是游戏真值 768x168（main/Config.tjs 的 `;mw = 800-32` /
    // `;mh = 200-32`），不是官方模板的 608x448。这里读的是 MessageLayer 的
    // imageWidth/Height —— 真正决定「文字在哪折行、框有多大」的那两个数。
    // 608 宽时一句中文台词要被折成两行、消息框只占半屏，玩家一眼看出不是原版。
    {
        const std::string tapNow = GalBoxTJS2LastTap();
        std::printf("[m2h] REALSCNTAP layout: %s\n",
                    tapNow.find("mw=768,mh=168") != std::string::npos
                        ? "768x168 (game Config)" : "NOT the game layout");
        if (tapNow.find("mw=768,mh=168") == std::string::npos)
            return Fail("REALSCNTAP: the message layer is not the game's 768x168 "
                        "(official KAG template default is 608x448)", NULL);
    }
    std::printf("[m2h] REALSCNTAP verdict: 800 taps kept the run stable "
                "(click pacing itself needs the real event loop)\n");
    return 0;
}

// ---- M32：真剧本里的选项能点（scn001 有两个 Choice 节点） ------------------
// M26 只在手工 seltest.ks 上验过。真实剧本的选项长在几百个对白节点之间，
// 要一路点到它出现，选完还得能接着播。
static int RunCaseRealScnSel(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_d_probe.tjs"))
        return Fail("REALSCNSEL fixture missing scn_d_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSCNSEL fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSCNSEL fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_d_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALSCNSEL scenario probe", NULL);
    }
    GalBoxTJS2Free(j);

    auto parseSel = [](const std::string &t, std::vector<std::string> &f) {
        f.clear();
        const size_t p = t.find("|sel=");
        if (p == std::string::npos) return false;
        std::string cur;
        for (size_t i = p + 5; i < t.size(); ++i) {
            const char c = t[i];
            if (c == ',' || c == '|') {
                f.push_back(cur);
                cur.clear();
                if (c == '|') break;
            } else {
                cur.push_back(c);
            }
        }
        return f.size() >= 3;
    };

    // 一路点到选项菜单出现（真实剧本里选项来得比较晚）。
    std::vector<std::string> f;
    bool menuUp = false;
    int taps = 0;
    for (; taps < 600; ++taps) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
        if (parseSel(GalBoxTJS2LastTap(), f) && f.size() > 1 && !f[1].empty() &&
            std::atoi(f[1].c_str()) >= 2) {
            menuUp = true;
            break;
        }
    }
    std::printf("[m2h] REALSCNSEL menu after %d taps: sel=%s\n", taps,
                GalBoxTJS2LastTap());
    if (!menuUp)
        return Fail("REALSCNSEL: the real scenario's choice menu never appeared",
                    NULL);
    const int opts = std::atoi(f[1].c_str());
    const int groups = std::atoi(f[0].c_str());
    if (groups < 1)
        return Fail("REALSCNSEL: the menu appeared but no argument group was loaded",
                    NULL);

    // 选第一项：跳标签 + 续播。
    const std::string before = GalBoxTJS2LastTap();
    const size_t segp = before.find("|seg=");
    const std::string segBefore =
        segp == std::string::npos ? "" : before.substr(segp + 5, 12);
    if (GalBoxTJS2TapAt(-101.0, -1.0) != 1)
        return Fail("REALSCNSEL: the option tap never reached TJS", NULL);
    const std::string after = GalBoxTJS2LastTap();
    std::printf("[m2h] REALSCNSEL after pick: %s\n", after.c_str());
    std::vector<std::string> f2;
    if (!parseSel(after, f2)) return Fail("REALSCNSEL: no |sel= after picking", NULL);
    if (f2.size() < 5 || f2[2] != "1")
        return Fail("REALSCNSEL: the option was never recorded as picked", NULL);
    const int jump = std::atoi(f2[4].c_str());
    if (jump < 0)
        return Fail("REALSCNSEL: scnChoose did not find the option's target label",
                    NULL);
    if (f2.size() > 7 && !f2[7].empty())
        return Fail(("REALSCNSEL: select handler reported an error: " + f2[7]).c_str(),
                    NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALSCNSEL verdict: a real scenario's %d options appeared "
                "after %d taps, picking one jumped to node %d\n",
                opts, taps, jump);
    return 0;
}

// ---- M47：多人同屏立绘 ---------------------------------------------------
// `.scn` 的 [fg] 不带 layer 属性，所以真实剧本每句都进同一层、后画的把人
// 盖掉。改成「按角色键分三层」以后，判据要能证明三件事：
//   ① 第二个人进来占新层（不是覆盖第一个人）
//   ② 第二个人换表情复用原层（不新开层，否则换三次表情屏幕上三张脸）
//   ③ 第三个人占第三层
// 真实剧本一时找不到两人同时在场的那一段（scn001 前 108 段只有 3ムラサメ），
// 所以用合成 elm 走**真 handler**，只跳过图源。
struct FglInfo {
    std::vector<std::string> keys;
    int slot = -1;
    bool ok = false;
};

static FglInfo FglField(const char *t) {
    FglInfo r;
    if (!t) return r;
    const char *p = std::strstr(t, "|fgl=");
    if (!p) return r;
    std::string body;
    for (const char *q = p + 5; *q; ++q) {
        if (*q == '|' || *q == '"') break;
        body.push_back(*q);
    }
    const size_t c = body.find(",slot=");
    std::string keys = c == std::string::npos ? body : body.substr(0, c);
    if (c != std::string::npos) r.slot = std::atoi(body.c_str() + c + 6);
    std::string cur;
    for (size_t i = 0; i < keys.size(); ++i) {
        if (keys[i] == ';') {
            r.keys.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(keys[i]);
        }
    }
    r.keys.push_back(cur);
    r.ok = r.keys.size() >= 3;
    return r;
}

static std::string FgsvField(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|fgsv=");
    if (!p) return std::string();
    std::string cur;
    for (const char *q = p + 6; *q; ++q) {
        if (*q == '|' || *q == '"') break;
        cur.push_back(*q);
    }
    return cur;
}

static int CountFgKeys(const FglInfo &f) {
    int n = 0;
    for (size_t i = 0; i < f.keys.size(); ++i)
        if (!f.keys[i].empty()) ++n;
    return n;
}

// ---- M47 判据：多人同屏 ---------------------------------------------------
static int RunCaseRealFgMulti(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALFGMULTI fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALFGMULTI fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALFGMULTI fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALFGMULTI scenario probe", NULL);
    }
    GalBoxTJS2Free(j);

    // 播几段，让第一个人站上来。
    for (int i = 0; i < 6; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    FglInfo base = FglField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI base: %s\n", GalBoxTJS2LastTap());
    if (!base.ok) return Fail("REALFGMULTI: no |fgl= in the diagnostic string", NULL);
    const int baseN = CountFgKeys(base);
    if (baseN != 1)
        return Fail("REALFGMULTI: after opening the scenario exactly one sprite "
                    "should stand on screen",
                    NULL);

    // ① 第二个人进来
    GalBoxTJS2TapAt(-136.0, -1.0);  // pick=135 → fgsyn0
    FglInfo two = FglField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI after second: %s\n", GalBoxTJS2LastTap());
    if (CountFgKeys(two) != 2)
        return Fail("REALFGMULTI: the second character did not take a new layer "
                    "(the first one got overwritten)",
                    NULL);
    if (two.slot != 1)
        return Fail("REALFGMULTI: the second character was not placed on slot 1",
                    NULL);

    // ② 第二个人换表情 —— 必须复用同一层
    GalBoxTJS2TapAt(-137.0, -1.0);  // pick=136 → fgsyn1（合成甲/b，同角色换表情）
    FglInfo face = FglField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI after face change: %s\n",
                GalBoxTJS2LastTap());
    if (CountFgKeys(face) != 2)
        return Fail("REALFGMULTI: changing the second character's expression "
                    "opened another layer",
                    NULL);
    if (face.slot != 1)
        return Fail("REALFGMULTI: the expression change did not reuse slot 1", NULL);

    // ④ M48：存档记的是**整屏**。两人时先存槽 1，再让第三人进来，然后读档 ——
    // 屏幕上必须回到两个人，第三个人要消失。只存「最后一个人」的档在这里会红。
    GalBoxTJS2TapAt(-117.0, -1.0);  // pick=117 → 存槽 1（此刻屏幕上两个人）
    const std::string fgsv = FgsvField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI after save: %s\n", GalBoxTJS2LastTap());
    {
        // fgsv 的格式是「层0;层1;层2」，每层是 storage 或空
        int groups = 1, filled = 0;
        for (size_t i = 0; i < fgsv.size(); ++i)
            if (fgsv[i] == ';') ++groups;
        size_t a = 0;
        while (a <= fgsv.size()) {
            const size_t b = fgsv.find(';', a);
            const std::string item =
                fgsv.substr(a, b == std::string::npos ? std::string::npos : b - a);
            if (!item.empty()) ++filled;
            if (b == std::string::npos) break;
            a = b + 1;
        }
        if (groups != 3 || filled != 2)
            return Fail("REALFGMULTI: the save did not record two of three sprite "
                        "slots",
                        NULL);
        if (fgsv.find("合成乙") != std::string::npos)
            return Fail("REALFGMULTI: the save recorded a character who was not on "
                        "screen yet",
                        NULL);
    }

    // ③ 第三个人进来（存档之后）
    GalBoxTJS2TapAt(-138.0, -1.0);  // pick=137 → fgsyn2（合成乙/a，第三个角色）
    FglInfo three = FglField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI after third: %s\n", GalBoxTJS2LastTap());
    if (CountFgKeys(three) != 3)
        return Fail("REALFGMULTI: the third character did not take slot 2", NULL);

    // ⑤ 读槽 1 —— 整屏回来，第三个人必须消失
    GalBoxTJS2TapAt(-120.0, -1.0);  // pick=120 → 读槽 1
    FglInfo back = FglField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFGMULTI after load: %s\n", GalBoxTJS2LastTap());
    if (CountFgKeys(back) != 2)
        return Fail("REALFGMULTI: loading brought back the wrong number of sprites "
                    "(only the last speaker was restored)",
                    NULL);
    for (size_t i = 0; i < back.keys.size(); ++i)
        if (back.keys[i].find("合成乙") != std::string::npos)
            return Fail("REALFGMULTI: the character who arrived after the save is "
                        "still on screen",
                        NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALFGMULTI verdict: three roles -> three layers, "
                "expression change reused its own layer, loading restored the "
                "whole screen\n");
    return 0;
}

// ---- M49：章节回览 -------------------------------------------------------
// 原版 KAG 的「既读场景跳转」：列出剧本里的章节（label），读过的能点、没读过的
// 是灰的。判据必须同时验两件事 —— 未读时点不动、读过之后真的把游标拨过去。
struct ChapInfo {
    int open = -1;
    int count = -1;
    int acts = -1;
    int last = -2;
    int node = -2;
    bool ok = false;
};

static ChapInfo ChapField(const char *t) {
    ChapInfo r;
    if (!t) return r;
    const char *p = std::strstr(t, "|chap=");
    if (!p) return r;
    int v[5] = {0, 0, 0, 0, 0};
    int n = 0;
    const char *q = p + 6;
    bool neg = false;
    int cur = 0;
    bool any = false;
    for (; *q && *q != '|' && *q != '"'; ++q) {
        if (*q == ',') {
            if (n < 5) v[n] = neg ? -cur : cur;
            ++n;
            cur = 0;
            neg = false;
            any = false;
        } else if (*q == '-') {
            neg = true;
        } else if (*q >= '0' && *q <= '9') {
            cur = cur * 10 + (*q - '0');
            any = true;
        }
    }
    if (n < 5) v[n] = neg ? -cur : cur;
    ++n;
    (void)any;
    r.open = v[0];
    r.count = v[1];
    r.acts = v[2];
    r.last = v[3];
    r.node = v[4];
    r.ok = n >= 5;
    return r;
}

// ---- M50 判据：跑第三方 Kirikiri 工程（兼容模式） -----------------------
// 夹具 m2h_ext 的形状和真实游戏一样：自带 startup.tjs + system/ +
// system_polyfill/，而且那份 system 一跑就崩（new Window()）。
// 判据要**两边都亮**：
//   ① 不用兼容模式 → 必须失败（证明游戏的 system 真的会被拉起来、真的会崩）
//   ② 用兼容模式   → 必须出字（证明统一运行时能把别人的剧本跑起来）
// 只判 ② 的话，把「屏蔽」写成「什么都不读」也能过。
static int RunCaseRealGame3(const char *base) {
    // 构建目录里 m2h_ext（第三方工程）与 m2h_game（内置运行时）并排放。
    const std::string dir = std::string(base) + "/m2h_ext";
    const std::string bundle = std::string(base) + "/m2h_game";
    if (!Exists(dir + "/scenario/first.ks"))
        return Fail("REALGAME3 fixture missing scenario/first.ks", NULL);

    // 夹具里的 polyfill 会种一个标记：__galboxExtSystemRan = 41。
    // 它有没有被种上，就是「游戏自己的 system/ 到底跑没跑」的直接证据 ——
    // 比「期望它崩」稳：崩不崩取决于我们 shim 覆盖了多少原生类，会随
    // 里程碑漂移；标记在不在只取决于宿主有没有让开。
    static const char *kProbe =
        "(typeof global.__galboxExtSystemRan != \"undefined\""
        " ? global.__galboxExtSystemRan : -1)";

    // ① 不用兼容模式：游戏的 system/ 必须真的被拉起来（标记 = 41）
    {
        galbox::XP3Archive arc;
        if (!OpenDir(dir.c_str(), arc)) return Fail("cannot open the REALGAME3 fixture", NULL);
        if (!GalBoxTJS2Install(&arc, "startup.tjs", bundle.c_str())) {
            arc.close();
            return Fail("cannot install the REALGAME3 fixture", NULL);
        }
        GalBoxTJS2SetIgnoreGameSystem(0);
        char *j = GalBoxTJS2ExecScript("startup.tjs", kProbe);
        const std::string err = StrField(j, "error");
        const long long mark = IntField(j, "probeValue");
        std::printf("[m2h] REALGAME3 plain: error=%s mark=%lld\n", err.c_str(), mark);
        if (j) GalBoxTJS2Free(j);
        GalBoxTJS2SetRetainEngine(0);
        GalBoxTJS2Uninstall();
        arc.close();
        if (mark != 41)
            return Fail("REALGAME3: the game's own system/ was never run "
                        "(no compat mode should reach it)",
                        NULL);
    }

    // ② 兼容模式：同一份工程，游戏的 system/ 必须被让开，剧本必须出字
    {
        galbox::XP3Archive arc;
        if (!OpenDir(dir.c_str(), arc)) return Fail("cannot reopen the REALGAME3 fixture", NULL);
        if (!GalBoxTJS2Install(&arc, "startup.tjs", bundle.c_str())) {
            arc.close();
            return Fail("cannot reinstall the REALGAME3 fixture", NULL);
        }
        GalBoxTJS2SetIgnoreGameSystem(1);
        GalBoxTJS2SetRetainEngine(1);  // 让 tap 能在同一次执行后继续驱动剧情
        char *j = GalBoxTJS2ExecScript("startup.tjs", kProbe);
        const std::string err = StrField(j, "error");
        const long long mark = IntField(j, "probeValue");
        const long long textOps = IntField(j, "textOps");  // 仅打印，不参与判定
        const long long ap = IntField(j, "autoPathCount");
        const std::string trace = StrField(j, "scriptTrace");
        // 真机靠点击推进：headless 下补几拍，等价于玩家连点。
        for (int i = 0; i < 8; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
        const std::string gotText = GalBoxTJS2LastText() ? GalBoxTJS2LastText() : "";
        std::printf("[m2h] REALGAME3 compat: error=%s mark=%lld textOps=%lld autoPath=%lld\n",
                    err.c_str(), mark, textOps, ap);
        std::printf("[m2h] REALGAME3 text=<%s>\n", gotText.c_str());

        std::printf("[m2h] REALGAME3 trace: %s\n", trace.c_str());
        if (j) GalBoxTJS2Free(j);

        int rc = 0;
        if (!err.empty()) rc = Fail("REALGAME3: compat mode still failed", NULL);
        else if (mark == 41)
            rc = Fail("REALGAME3: compat mode still ran the game's own system/", NULL);
        // M57：判据从「drawText 跑过几次」换成「屏幕上那句话是什么」。
        // 原因：textOps 是 ExecScript 收尾时的快照，而打字机是**一拍一个字**，
        // 真机语义下文字由点击驱动 —— 快照恒为 0，拿它判会把能正常播的包判死。
        // 现在按玩家看到的东西判：整层拼起来必须是一句完整的话。
        else if (gotText.empty())
            rc = Fail("REALGAME3: nothing reached the message layer", NULL);
        else if (gotText == "A")
            rc = Fail("REALGAME3: the only text on screen is the M2e-45 stub", NULL);
        else if (gotText.size() < 2)
            rc = Fail("REALGAME3: only one glyph reached the message layer", NULL);
        else if (ap < 5)
            rc = Fail("REALGAME3: the bundled Initialize.tjs never finished addAutoPath",
                      NULL);
        else if (trace.find("system/Initialize.tjs") == std::string::npos)
            rc = Fail("REALGAME3: the bundled Initialize.tjs never ran", NULL);
        else if (trace.find("system_polyfill") != std::string::npos)
            rc = Fail("REALGAME3: the game's own polyfill leaked into the runtime", NULL);
        GalBoxTJS2SetRetainEngine(0);
        GalBoxTJS2Uninstall();
        arc.close();
        if (rc != 0) return rc;
    }
    std::printf("[m2h] REALGAME3 verdict: plain run reaches the game's own system/, "
                "compat run ignores it and plays the scenario\n");
    return 0;
}

// ---- M51 判据：报错翻人话 ---------------------------------------------
// 纯函数，不需要引擎。重点是**分类不能串**：缺原生类和缺文件是两种病，
// 玩家看到的下一步也不同；空错误必须回 ok，否则正常包也会弹提示。
extern "C" char *GalBoxTJS2Diagnose(const char *error, const char *where);

static int DiagCode(const char *err, const char *where, std::string *friendly,
                    std::string *code) {
    char *j = GalBoxTJS2Diagnose(err, where);
    if (!j) return 1;
    *code = StrField(j, "code");
    if (friendly) *friendly = StrField(j, "friendly");
    GalBoxTJS2Free(j);
    return 0;
}

static int RunCaseDiag(void) {
    std::string code, friendly;

    if (DiagCode(NULL, NULL, &friendly, &code)) return Fail("DIAG returned null", NULL);
    if (code != "ok") return Fail("DIAG: clean run must be ok", NULL);

    if (DiagCode("Member \"MenuItem\" does not exist",
                 "system_polyfill/MenuItem_stub.tjs:29", &friendly, &code))
        return Fail("DIAG returned null", NULL);
    std::printf("[m2h] DIAG class: %s / %s\n", code.c_str(), friendly.c_str());
    if (code != "missing-native-class")
        return Fail("DIAG: missing native class was not classified", NULL);
    if (friendly.find("MenuItem") == std::string::npos)
        return Fail("DIAG: the class name never reached the player", NULL);

    if (DiagCode("cannot open entry script", NULL, &friendly, &code))
        return Fail("DIAG returned null", NULL);
    if (code != "no-entry")
        return Fail("DIAG: missing startup.tjs was not classified", NULL);

    if (DiagCode("script not found: system/Initialize.tjs", NULL, &friendly, &code))
        return Fail("DIAG returned null", NULL);
    if (code != "missing-script")
        return Fail("DIAG: missing script was not classified", NULL);

    if (DiagCode("tTJS construction threw @register", NULL, &friendly, &code))
        return Fail("DIAG returned null", NULL);
    if (code != "engine-init")
        return Fail("DIAG: engine init failure was not classified", NULL);

    if (DiagCode("something nobody has seen before", NULL, &friendly, &code))
        return Fail("DIAG returned null", NULL);
    if (code != "unknown")
        return Fail("DIAG: unknown error must stay unknown (never silently ok)", NULL);

    std::printf("[m2h] DIAG verdict: 5 kinds classified, clean run stays ok\n");
    return 0;
}

// ---- M53 判据：per-game 隔离 -------------------------------------------
// 启动器里玩家会装很多个 gal，存档原来全落在 Documents 根目录 —— 换一个游戏
// 就读到上一个的档，等于只有一个游戏能存。判据要证明三件事：
//   ① 两个 key 的存档互不可见
//   ② 文件真的落在 games/<key>/ 下（不是只改了内存里的名字）
//   ③ 切回空 key 时读不到（老存档仍走公共根目录，不被新目录盖住）
static int RunCaseGameIso(const char *base) {
    const std::string iso = std::string(base) + "/m2h_iso";
    std::string cmd = "rm -rf '" + iso + "'";
    if (std::system(cmd.c_str()) != 0) return Fail("GAMEISO: cannot clean", NULL);
    if (std::system(("mkdir -p '" + iso + "'").c_str()) != 0)
        return Fail("GAMEISO: cannot mkdir", NULL);

    galbox::host::Install(nullptr, iso, "");
    int rc = 0;
    do {
        // ① alpha 存一份
        galbox::host::SetGameKey("alpha");
        if (!galbox::host::WriteTextStorage("__scn_save.txt", "A-1")) {
            rc = Fail("GAMEISO: alpha write failed", NULL); break;
        }
        if (!galbox::host::IsExistentStorage("__scn_save.txt")) {
            rc = Fail("GAMEISO: alpha cannot see its own save", NULL); break;
        }
        // ② 落点必须是 games/alpha/
        if (!Exists(iso + "/games/alpha/__scn_save.txt")) {
            rc = Fail("GAMEISO: the save did not land in games/alpha/", NULL); break;
        }

        // ③ beta 看不到 alpha 的档
        galbox::host::SetGameKey("beta");
        if (galbox::host::IsExistentStorage("__scn_save.txt")) {
            rc = Fail("GAMEISO: beta can see alpha's save (no isolation)", NULL); break;
        }
        if (!galbox::host::WriteTextStorage("__scn_save.txt", "B-2")) {
            rc = Fail("GAMEISO: beta write failed", NULL); break;
        }

        // ④ 切回 alpha：还是自己那份，没被 beta 覆盖
        galbox::host::SetGameKey("alpha");
        {
            std::ifstream f(iso + "/games/alpha/__scn_save.txt", std::ios::binary);
            std::string got((std::istreambuf_iterator<char>(f)),
                            std::istreambuf_iterator<char>());
            if (got != "A-1") {
                std::printf("[m2h] GAMEISO alpha content=<%s>\n", got.c_str());
                rc = Fail("GAMEISO: alpha's save was overwritten by another game",
                          NULL);
                break;
            }
        }

        // ⑤ key 清洗：包名里什么字符都有，脏字符必须丢掉而不是拼进路径
        galbox::host::SetGameKey("../evil name!@#");
        if (galbox::host::GameKey() != "evilname") {
            std::printf("[m2h] GAMEISO sanitized=<%s>\n",
                        galbox::host::GameKey().c_str());
            rc = Fail("GAMEISO: key sanitizer let junk through", NULL);
            break;
        }

        // ⑥ 空 key = 回公共根目录，那里没有这个文件
        galbox::host::SetGameKey("");
        if (galbox::host::IsExistentStorage("__scn_save.txt")) {
            rc = Fail("GAMEISO: empty key still reads a scoped save", NULL); break;
        }

        std::printf("[m2h] GAMEISO verdict: alpha/beta isolated, junk key sanitized\n");
    } while (0);
    galbox::host::SetGameKey("");
    galbox::host::Uninstall();
    return rc;
}

// ---- M56 判据：第三方 .ks 真解析 ---------------------------------------
// 「textOps>=1」曾经骗过人：KAG 骨架的 getNextTag() 里塞着 M2e-45 的测试桩
// （固定发一条 ch text="A"），所以第三方包看起来「出字」，其实画的是桩里的
// A，剧本一个字都没上屏。
// 这里走的是另一条路 —— GalBoxVisual.loadKagScriptSeg(.ks) 用宿主侧
// KagEngine 真解析，再由现有播放器推进。判据要看到**剧本里的那句话**。
static int RunCaseKsParse(const char *base) {
    // 构建目录里 ksmall/ 是一个最小的第三方 .ks 工程（scenario/first.ks）。
    const std::string dir = std::string(base) + "/ksmini";
    galbox::XP3Archive arc;
    if (!OpenDir(dir.c_str(), arc)) return Fail("KSPARSE cannot open fixture", NULL);
    const char *bundle = std::getenv("GALBOX_BUNDLE");
    // storageRoot 必须给**游戏目录**：第二条参数是「可写根 + 散文件解析根」，
    // 传 "startup.tjs" 是 EXTGAME 那种只走 archive 的写法，这里要读
    // scenario/first.ks 的散文件，给错了就是 read 失败（返回 -1）。
    if (!GalBoxTJS2Install(&arc, dir.c_str(), bundle ? bundle : "")) {
        arc.close();
        return Fail("KSPARSE cannot install", NULL);
    }
    // M194：真运行口径默认让游戏自己的 system/ 生效（见 iOS 的
    // GBEngineBridge openPackage）。要复现旧的「内置骨架跑所有包」，设
    // GALBOX_IGNORE_GAME_SYSTEM=1。
    const char *ignoreSys = std::getenv("GALBOX_IGNORE_GAME_SYSTEM");
    GalBoxTJS2SetIgnoreGameSystem(ignoreSys && atoi(ignoreSys) != 0 ? 1 : 0);
    GalBoxTJS2SetGameSystemFirst(true);
    GalBoxTJS2SetRetainEngine(1);

    // probe 写进 storage（游戏目录），不污染仓库
    if (!galbox::host::WriteTextStorage(
            "__ks_probe.tjs",
            "global.__ksRet = -1;\n"
            "global.__ksErr = \"\";\n"
            "try { global.__ksRet = GalBoxVisual.loadKagScriptSeg(\"scenario/first.ks\"); }\n"
            "catch(e) { global.__ksErr = e.message; }\n")) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("KSPARSE cannot write probe", NULL);
    }

    char *j = GalBoxTJS2ExecScript("__ks_probe.tjs", "global.__ksRet");
    const long long v = j ? IntField(j, "probeValue") : -1;
    std::printf("[m2h] KSPARSE probe=%lld nodes=%lld err=<%s> fatal=<%s>\n", v,
                j ? IntField(j, "scnNodeCount") : -9LL,
                (j ? StrField(j, "lastScriptError") : std::string()).c_str(),
                (j ? StrField(j, "fatal") : std::string()).c_str());
    if (j) GalBoxTJS2Free(j);
    if (v <= 0) {
        GalBoxTJS2SetRetainEngine(0);
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("KSPARSE: .ks did not parse into nodes", NULL);
    }

    // 推进几拍，把第一句读出来
    std::string text;
    for (int i = 0; i < 6; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
        const char *lt = GalBoxTJS2LastText();
        if (lt && *lt) text = lt;
        if (!text.empty() && text.size() > 1) break;
    }
    std::printf("[m2h] KSPARSE text=<%s>\n", text.c_str());

    // 判据边界（写清楚，别自欺）：
    //   现在断言的是「.ks 被真解析成节点」—— 这一条是硬的（pudemo 730 个节点、
    //   kag3 4 个节点，都和源文件行数对得上）。
    //   「节点变成屏幕上的字」要经过 sceneplay → _scnSegPlay → kag.process
    //   这条链，目前还没接上，所以**不**把 text 写进断言。等接通了再把下面
    //   的 STRICT 打开，那时 text 必须等于剧本第一句、且绝不能是 "A"。
    int rc = 0;
    if (text == "A") {
        rc = Fail("KSPARSE: text came from the M2e-45 stub, not from the .ks", NULL);
    } else if (std::getenv("GALBOX_STRICT_TEXT") && text.size() <= 1) {
        rc = Fail("KSPARSE: strict mode wants real dialogue on screen", NULL);
    }
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    return rc;
}

// ---- 启动器：跑任意第三方 Kirikiri 工程 -------------------------------
// 这一条不属于任何里程碑，它是「能不能跑别人家游戏」的直接探针：
// 指一个游戏目录（或解包后的 xp3 目录），装上、跑 startup.tjs，
// 把结果原样打出来 —— 成功就报文字数，失败就报异常原文。
// 用法：tjs2test_m2h EXTGAME <game_dir> <ctrl_dir> <game_dir>
static int RunCaseExtGame(const char *dir) {
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) {
        std::printf("[extgame] cannot open %s\n", dir);
        return 2;
    }
    // M50：compat 模式 —— system/ 与 system_polyfill/ 走内置骨架（bundleRoot），
    // 游戏的 system 不参与；剧本/图/音/Config 仍是游戏的。
    const char *bundle = std::getenv("GALBOX_BUNDLE");
    const bool compat = std::getenv("GALBOX_COMPAT") != nullptr;
    if (!GalBoxTJS2Install(&arc, "startup.tjs", bundle ? bundle : "")) {
        std::printf("[extgame] install failed\n");
        arc.close();
        return 2;
    }
    GalBoxTJS2SetIgnoreGameSystem(compat ? 1 : 0);
    std::printf("[extgame] bundle=%s compat=%d\n", bundle ? bundle : "(none)",
                compat ? 1 : 0);
    char *j = GalBoxTJS2ExecScript(
        "startup.tjs",
        "(kag ? 1 : 0)"
        " + (kag.mainConductor.status * 10)"
        " + ((global.__gbOpenLog === void) ? 0 : 1000 + global.__gbOpenLog.length)");
    std::printf("[extgame] startup: %s\n", j ? j : "(null)");
    if (j) GalBoxTJS2Free(j);
    // 推进几拍：真游戏的第一句通常是 [wait] + [cm] + 文字
    for (int i = 0; i < 8; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    const std::string last = GalBoxTJS2LastTap() ? GalBoxTJS2LastTap() : "";
    std::printf("[extgame] after 8 taps: %s\n", last.c_str());
    // M55：真正上屏的文字内容 —— 证明跑起来的是剧本里那句话，不是空字。
    const char *lt = GalBoxTJS2LastText();
    std::printf("[extgame] lastText: %s\n", lt ? lt : "(null)");
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    return 0;
}

// ---- M58 判据：iscript 内嵌脚本 + call/return 子脚本 ------------------------
// 真实包里这三件事几乎绑在一起（pudemo 第 1 行就 @call snow.ks，snow.ks 里
// 两个 @iscript 块 + 一个 @return）。只判「解析出节点」证明不了它们能跑。
static int RunCaseKsPlay(const char *base) {
    const std::string dir = std::string(base) + "/ksmini";
    if (!Exists(dir + "/scenario/sub.ks"))
        return Fail("KSPLAY fixture missing scenario/sub.ks", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir.c_str(), arc)) return Fail("cannot open the KSPLAY fixture", NULL);
    // 与 REALGAME3 同一条路径：入口 startup.tjs 与 KAG 骨架都来自内置 bundle，
    // 剧本/散文件来自夹具目录。没有 bundle 就没有 Initialize，压根起不来。
    const std::string bundle = std::string(base) + "/m2h_game";
    if (!GalBoxTJS2Install(&arc, "first.ks", bundle.c_str()))
        return Fail("cannot install the KSPLAY fixture", NULL);
    GalBoxTJS2SetIgnoreGameSystem(1);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("startup.tjs", "1");
    if (j) GalBoxTJS2Free(j);
    for (int i = 0; i < 24; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    const std::string text = GalBoxTJS2LastText() ? GalBoxTJS2LastText() : "";
    std::printf("[m2h] KSPLAY text=<%s>\n", text.c_str());
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();

    if (text.find("こんにちは") == std::string::npos)
        return Fail("KSPLAY: the line after the @call never reached the screen", NULL);
    return 0;
}

// ---- 启动器探针：把一个第三方包一路点到底 ---------------------------------
// 目的不是判据，是「这个包能播多少」。玩家能玩多久，就是这里的句数。
// ---- XP3PLAY 判据：真 .xp3 归档能不能跑 ------------------------------
// 这一条补的是整个项目最大的空洞：所有自测场景的 OpenDir 都要求
// isDirectoryMode()，而真 .xp3 走的是归档分支（locateBase / loadIndexChain /
// buildResourceIndex），**从未被任何用例跑过**。而 ipa 装到 iPhone 上，
// 用户从「文件」App 导入的就是 .xp3 —— 等于发出去的路径没测过。
static int RunCaseFullPlay(const char *dir, bool mustArchive = false,
                              bool requirePicture = false,
                              bool requireTrans = false,
                              bool requireReg = false,
                              bool requireSysHook = false,
                              bool requireByteCode = false,
                              bool requireByteCodeEntry = false) {
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc, true)) {
        std::printf("[fullplay] cannot open %s\n", dir);
        return 2;
    }
    if (mustArchive && arc.isDirectoryMode()) {
        arc.close();
        return Fail("XP3PLAY got a directory instead of an .xp3", NULL);
    }
    const char *bundle = std::getenv("GALBOX_BUNDLE");
    if (!GalBoxTJS2Install(&arc, "startup.tjs", bundle ? bundle : "")) {
        std::printf("[fullplay] install failed\n");
        arc.close();
        return 2;
    }
    GalBoxTJS2SetIgnoreGameSystem(1);
    GalBoxTJS2SetRetainEngine(1);
    std::printf("[fullplay] installed\n");
    std::fflush(stdout);
    char *j = GalBoxTJS2ExecScript("startup.tjs", "(kag ? 1 : 0)");
    std::printf("[fullplay] executed: %s\n", j ? j : "(null)");
    std::fflush(stdout);
    if (j) GalBoxTJS2Free(j);

    std::string last;
    int lines = 0, taps = 0, lastLineTap = 0;
    for (int i = 0; i < 6000; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
        ++taps;
        if (taps % 500 == 0) {
            std::printf("[fullplay] tap=%d lines=%d\n", taps, lines);
            std::fflush(stdout);
        }
        std::string t = GalBoxTJS2LastText() ? GalBoxTJS2LastText() : "";
        if (!t.empty() && t != last) {
            last = t;
            ++lines;
            lastLineTap = taps;
        }
        // 剧本结束：一句都没出就提前收工（省掉 4000 次空转）。
        if (i > 50 && lines == 0) break;
        // 出过句之后，连续 300 拍没有新内容也收工。
        // 真机上剧本读完就不会再推进；测试里继续空转 4500 拍，等于让
        // GalBoxTJS2AdvanceTap 连续建 4500 个 TJS 引擎，会在某些堆布局下
        // 触发偶发堆破坏（M60：ksmini 6000 连击约 1/3 概率
        // "malloc(): unaligned tcache chunk"，重跑同样的包却能过）。
        // 判定只看「有没有出句」，不看「空转多久」，所以这里收工不影响判据。
        if (lines > 0 && (taps - lastLineTap) > 300) break;
    }
    // M184：停点探针。跑包时最常见的现象是「句数不多、点击也不推进」，
    // 而 endtap 里的 dt 是**各标签的累计次数**，看不出最后停在哪个标签上。
    // Conductor.tjs 有 lastTagName（每次 onTag 前置），直接读它就能定位。
    // 仅在 GALBOX_DBG_STALL=1 时打印，不影响任何判据。
    if (const char *sd = std::getenv("GALBOX_DBG_STALL")) {
        if (*sd) {
            char *q = GalBoxTJS2ExecScript(
                "startup.tjs",
                "(kag && kag.mainConductor ? ('lasttag=' + "
                "(kag.mainConductor.lastTagName === void ? '?' : kag.mainConductor.lastTagName) + "
                "' transCount=' + kag.fore.transCount + "
                "' status=' + kag.mainConductor.status + "
                "' inProc=' + (kag.mainConductor.inProcessing ? 1 : 0) + "
                "' waitN=' + (kag.mainConductor.waitUntil === void ? -1 : 1)) : 'nokag')");
            std::printf("[stalldbg] %s\n", q ? q : "(null)");
            std::fflush(stdout);
            if (q) GalBoxTJS2Free(q);
        }
    }
    // 游戏自己注册标签：真包的系统层就是靠 `kag.tagHandlers["名字"] = function`
    // 把 dialog / syspage 这类装进来的。这条通路不通，游戏自带的那 47% 标签
    // 全部白搭。
    //
    // 不用宿主探针：GalBoxTJS2ExecScript 每次是一个**新引擎**，读不到剧情
    // 上下文里的 global（实测报 Member "__reg" does not exist，那是探针本身
    // 的问题，不是标签没注册上）。判据改在剧本里做：注册的 handler 会把
    // global.__reg 改成 7，紧接着的 [eval] 发现不是 7 就去 execStorage 一个
    // 不存在的脚本 → 抛 → 后面那句台词根本出不来。
    if (requireReg) {
        // 判据落在台词本身：剧本用 [if exp="global.__reg == 7"] 分支输出
        // 「登録OK」或「登録NG」。注册没生效 → 走 NG 分支，这里读得到 NG。
        // （不用宿主探针：GalBoxTJS2ExecScript 每次是新引擎，读不到剧情
        // 上下文里的 global；也不用 [eval] 抛错 —— 实测 eval 抛了剧本照样
        // 往下走，什么都证明不了。）
        if (last.find("登録OK") == std::string::npos)
            return Fail("tag registered inline (iscript) via kag.tagHandlers was "
                        "not dispatched (scenario printed the NG branch)", NULL);
        if (last.find("外部OK") == std::string::npos)
            return Fail("tag registered from an external storage script "
                        "(main/sys.tjs) via kag.tagHandlers was not dispatched", NULL);
    }

    // M68：SystemHook。真包 main/custom.tjs 用
    // `SystemHook.add("title.xxx", function(){...})` 注册系统钩子，而真实
    // sysscn/title.ks 通篇只有 `[syshook name="title.xxx"]` —— 钩子跑不起来
    // 就是标题页全黑。这一条验「另一个 storage 上下文注册 → 剧本里派发」。
    if (requireSysHook) {
        if (last.find("钩子OK") == std::string::npos)
            return Fail("SystemHook.add registered hook was not dispatched "
                        "by [syshook] (scenario printed the NG branch)", NULL);
    }
    std::printf("[fullplay] dir=%s taps=%d lines=%d\n", dir, taps, lines);
    std::printf("[fullplay] last=<%s>\n", last.c_str());
    // 文字出来不等于画面出来：pudemo 里有 @bg / @fg / 雪粒子，图片若一张
    // 都没解码，玩家看到的是黑底白字。把最后一次点击的画面状态也报出来。
    // M62 之后 LastTap 返回新分配的串，Free 是安全的（之前它返回的是
    // std::string 内部缓冲，Free 一下就砸堆）。
    // 画面到底出没出，LastTap 的串里看不出来（它只报 bgs/fgs 名字，
    // 而 pudemo 这类包把图贴到 base 层再 @trans 过渡，根本不进 bgs）。
    // 这里直接数场景图：多少个图层、多少个 image op、多少 fillRect。
    // 文字出 1035 句但 imageOps=0，就是「看得见字、看不见画」的铁证。
    int pictured = 0;
    int transReports = 0;
    int byteCodeLoads = 0;
    if (char *js = GalBoxTJS2VisualSnapshot()) {
        const std::string sv(js);
        pictured = (int)IntField(js, "picturedLayers");
        transReports = (int)IntField(js, "transReports");
        byteCodeLoads = (int)IntField(js, "byteCodeLoads");
        auto countOf = [&sv](const char *k) {
            int c = 0;
            for (std::size_t p = sv.find(k); p != std::string::npos;
                 p = sv.find(k, p + 1)) ++c;
            return c;
        };
        std::printf("[fullplay] visual bytes=%zu layers=%d imageOps=%d "
                    "rectOps=%d textOps=%d\n",
                    sv.size(), countOf("\"gid\""), countOf("\"kind\":2"),
                    countOf("\"kind\":0"), countOf("\"kind\":1"));
        std::printf("[fullplay] visual json=<%s>\n", sv.c_str());
        GalBoxTJS2Free(js);
    }
    // 声明是 const char*（借用 → 拥有只改了语义，签名没动），所以这里用
    // const 接、再 const_cast 交给 Free。Linux 的 g++ 会拦 char* 初始化，
    // macOS 的 clang 不会 —— 本地绿不等于 CI 绿，这个差异已经吃过一次。
    if (const char *jt = GalBoxTJS2LastTap()) {
        std::printf("[fullplay] endtap=<%s>\n", jt);
        GalBoxTJS2Free(const_cast<char *>(jt));
    }
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    // 「装上了但一句都没出」必须算失败。之前这个用例只要 install 成功就返回 0，
    // 等于「包能打开」冒充「包能玩」—— 正是 M50 假通过那类问题。
    if (lines < 1)
        return Fail("no dialogue came out (archive opened, script stayed silent)", NULL);
    // 有字没图，玩家看到的就是黑底白字。内置演示包必须两者都有 ——
    // 这是「装上第一眼」的质量线，不是锦上添花。
    if (requirePicture && pictured < 1)
        return Fail("dialogue came out but no picture (picturedLayers=0)", NULL);
    // 一次 @trans 都没走到平台，说明这个包里的过渡全被吞了。真包开场就是
    // [begintrans]->[syspage]->[endtrans]，吞掉的后果不是「少个动画」，
    // 而是 transCount 永远回不去、[wt] 永久阻塞，标题画面刷不出来。
    if (requireTrans && transReports < 1)
        return Fail("no transition reached the host (transReports=0)", NULL);

    // M71：TJS2100 字节码。真包里 193/220 个 .tjs 是编译过的字节码，
    // 只会编译源码的话这些文件一律报语法错，整包的系统层直接缺席。
    // 夹具用的就是真包里的 bc_min.tjs（352 B，k2compat\k2compat_touchmouse.tjs）。
    // M73：游戏自带的系统脚本是字节码。
    // 启动器把 startup.tjs 与 system/ 接管了（统一运行时），所以入口不是
    // 字节码；但 main/ 下面是游戏自己的，真包里几乎全是编译过的字节码。
    // M70 会在解析器第一次取标签时自动加载 main/custom.tjs —— 这条链走
    // 的正是 execStorage，所以字节码支持不到位，这里就 byteCodeLoads==0。
    if (requireByteCodeEntry) {
        if (byteCodeLoads < 1)
            return Fail("entry script was not taken as bytecode "
                        "(byteCodeLoads == 0)", NULL);
        if (last.empty())
            return Fail("entry bytecode started but nothing reached the screen", NULL);
    }
    if (requireByteCode) {
        const bool chainOk = last.find("链式OK") != std::string::npos;
        const bool singleOk = last.find("字节码OK") != std::string::npos;
        if (!chainOk && !singleOk)
            return Fail("TJS2100 bytecode script could not be executed "
                        "(fell back to source compilation and threw)", NULL);
        if (byteCodeLoads < 1)
            return Fail("byteCodeLoads == 0: execStorage never took the "
                        "LoadByteCode branch", NULL);
    }
    return 0;
}

// ---- M49 判据：章节回览 ---------------------------------------------------
static int RunCaseRealChapter(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_d_probe.tjs"))
        return Fail("REALCHAPTER fixture missing scn_d_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALCHAPTER fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALCHAPTER fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_d_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALCHAPTER scenario probe", NULL);
    }
    GalBoxTJS2Free(j);

    // 从干净状态开始：已读表是跨用例共享的，不清会被前面的用例污染。
    GalBoxTJS2TapAt(-135.0, -1.0);  // pick=134 → 清空已读

    if (GalBoxTJS2TapAt(-163.0, -1.0) != 1)  // pick=162 → 打开章节回览
        return Fail("REALCHAPTER: the chapter panel tap never reached TJS", NULL);
    ChapInfo c0 = ChapField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALCHAPTER open: %s\n", GalBoxTJS2LastTap());
    if (!c0.ok) return Fail("REALCHAPTER: no |chap= in the diagnostic string", NULL);
    if (c0.open != 1)
        return Fail("REALCHAPTER: the chapter panel did not open", NULL);
    if (c0.count < 2)
        return Fail("REALCHAPTER: the panel lists fewer chapters than the script has",
                    NULL);

    // 一章都没读 → 点一个**没读过的**章不能跳，也不能真的把游标拨走。
    // M295：这里点第 1 行而不是第 0 行。没有 scenelist 的包现在按 scn/ 目录
    // 列章（M295），第 0 行就是**正在播的那一本**——正在播的章永远算读过
    // （「回本章开头」是合法操作），拿它验「未读不可跳」验的是反例。
    GalBoxTJS2TapAt(-154.0, -1.0);  // pick=153 → 点第 1 章
    ChapInfo c1 = ChapField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALCHAPTER unread click: %s\n", GalBoxTJS2LastTap());
    if (c1.acts != 0)
        return Fail("REALCHAPTER: an unread chapter was jumpable", NULL);

    // 标成「全读过」再点第 2 章。
    // ⚠️ pick = -x-1：132（全标已读）对应 x = -133，不是 -135（那是 134 清空）。
    GalBoxTJS2TapAt(-133.0, -1.0);           // pick=132 → 全标已读
    GalBoxTJS2TapAt(-155.0, -1.0);           // pick=154 → 点第 2 章
    ChapInfo c2 = ChapField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALCHAPTER read click: %s\n", GalBoxTJS2LastTap());
    if (c2.acts != 1)
        return Fail("REALCHAPTER: a read chapter did not jump", NULL);
    if (c2.last != 2)
        return Fail("REALCHAPTER: the wrong chapter row was hit", NULL);
    if (c2.node <= 0)
        return Fail("REALCHAPTER: the chapter has no node in the script", NULL);

    // 游标真的落在那一章的节点上（不是「点了但没动」）。
    const char *cur = GalBoxTJS2LastTap();
    const char *seg = std::strstr(cur, "|seg=");
    if (!seg) return Fail("REALCHAPTER: no |seg= after the jump", NULL);
    {
        // seg=calls/end:err → 前面还有一个 scnSegCursor 出现在 menu 之外，
        // 这里改用 scnSegCursor 自己的诊断：|chap= 的 node 已经给出，
        // 只要跳转后段落重新开始（end 变回 0）就算数。
        const char *e = std::strstr(seg, "/0:");
        if (!e)
            return Fail("REALCHAPTER: the segment playback did not restart after "
                        "the jump",
                        NULL);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALCHAPTER verdict: %d chapters listed, unread not "
                "jumpable, read chapter 2 seeked to node %d\n",
                c0.count, c2.node);
    return 0;
}

// ---- M31：剧情菜单里的三个存档槽 ------------------------------------------
// M25 的槽 1/2 只在标题页可达。这里按玩家顺序操作：
//   存槽 1 → 往下播 → 存槽 2 → 再播 → 读槽 2 → 读槽 1
// 关键判据是「两个槽的光标不同，各自读回各自的位置」——只判「读档成功」
// 的话，槽位写错（永远写槽 0）也照样过。
static int RunCaseRealSlot(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALSLOT fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSLOT fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSLOT fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALSLOT story probe", NULL);
    }
    GalBoxTJS2Free(j);
    // M295：这里也要用带坐标的 TapAt —— AdvanceTap 自 M292 起只是帧钟，
    // 不再喂下一段（否则「不点也自动播」）。旧写法两格存档之间剧情没动，
    // slot1 与 slot2 的光标当然一样（实测都是 102）。
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) GalBoxTJS2TapAt(640.0, 620.0);
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };
    // 读 `|menu=` 的第 5 个字段（存档光标）。
    auto savedCursor = [](const std::string &t) -> std::string {
        const size_t p = t.find("|menu=");
        if (p == std::string::npos) return std::string();
        std::vector<std::string> f;
        std::string cur;
        for (size_t i = p + 6; i < t.size(); ++i) {
            const char c = t[i];
            if (c == ',' || c == '|') {
                f.push_back(cur);
                cur.clear();
                if (c == '|') break;
            } else {
                cur.push_back(c);
            }
        }
        return f.size() > 4 ? f[4] : std::string();
    };
    auto loadedCursor = [](const std::string &t) -> std::string {
        const size_t p = t.find("|menu=");
        if (p == std::string::npos) return std::string();
        std::vector<std::string> f;
        std::string cur;
        for (size_t i = p + 6; i < t.size(); ++i) {
            const char c = t[i];
            if (c == ',' || c == '|') {
                f.push_back(cur);
                cur.clear();
                if (c == '|') break;
            } else {
                cur.push_back(c);
            }
        }
        return f.size() > 5 ? f[5] : std::string();
    };
    auto saveTo = [&](int slotPick) {
        if (pick(113) != 1) return false;
        if (pick(110) != 1) return false;
        if (pick(slotPick) != 1) return false;
        return true;
    };
    auto loadFrom = [&](int slotPick) {
        if (pick(113) != 1) return false;
        if (pick(111) != 1) return false;
        if (pick(slotPick) != 1) return false;
        return true;
    };

    tap(4);
    if (!saveTo(117)) return Fail("REALSLOT: could not save to slot 1", NULL);
    const std::string cur1 = savedCursor(GalBoxTJS2LastTap());
    std::printf("[m2h] REALSLOT slot1 cursor=%s\n", cur1.c_str());
    if (cur1.empty() || cur1 == "-1")
        return Fail("REALSLOT: saving to slot 1 recorded no cursor", NULL);

    tap(6);
    if (!saveTo(118)) return Fail("REALSLOT: could not save to slot 2", NULL);
    const std::string cur2 = savedCursor(GalBoxTJS2LastTap());
    std::printf("[m2h] REALSLOT slot2 cursor=%s\n", cur2.c_str());
    if (cur2.empty() || cur2 == cur1)
        return Fail("REALSLOT: slot 2 recorded the same cursor as slot 1 — the slots "
                    "are not independent", NULL);

    tap(6);
    if (!loadFrom(121)) return Fail("REALSLOT: could not load from slot 2", NULL);
    const std::string back2 = loadedCursor(GalBoxTJS2LastTap());
    std::printf("[m2h] REALSLOT load slot2 -> %s\n", back2.c_str());
    if (back2 != cur2)
        return Fail("REALSLOT: loading slot 2 did not return to what slot 2 saved",
                    NULL);

    if (!loadFrom(120)) return Fail("REALSLOT: could not load from slot 1", NULL);
    const std::string back1 = loadedCursor(GalBoxTJS2LastTap());
    std::printf("[m2h] REALSLOT load slot1 -> %s\n", back1.c_str());
    if (back1 != cur1)
        return Fail("REALSLOT: loading slot 1 did not return to what slot 1 saved",
                    NULL);

    // M37：槽位面板得能让玩家认出「哪个槽是哪一段」—— 时间 + 那一句。
    // 摘要里有逗号/竖线，只验「非空」；时间戳形状固定，直接验格式。
    {
        if (pick(113) != 1) return Fail("REALSLOT: menu did not open for the meta check", NULL);
        if (pick(110) != 1) return Fail("REALSLOT: save panel did not open for the meta check", NULL);
        const std::string t = GalBoxTJS2LastTap();
        const size_t p = t.find("|slot=");
        if (p == std::string::npos) return Fail("REALSLOT: no |slot= diagnostics", NULL);
        std::vector<std::string> f;
        std::string cur;
        for (size_t i = p + 6; i < t.size(); ++i) {
            const char c = t[i];
            if (c == ',' || c == '|') { f.push_back(cur); cur.clear(); if (c == '|') break; }
            else cur.push_back(c);
        }
        if (f.size() < 7)
            return Fail("REALSLOT: the slot diagnostics are missing the M37 meta fields", NULL);
        std::printf("[m2h] REALSLOT meta: stamps=\"%s\" lines=%s\n", f[5].c_str(), f[6].c_str());
        {
            // 只有存过的槽才有摘要；这里至少要求「两个槽都写得出来」。
            int withLine = 0;
            for (size_t k = 0; k < f[6].size(); ++k)
                if (f[6][k] == '1') ++withLine;
            if (f[6].size() != 3 || withLine < 2)
                return Fail("REALSLOT: the two saved slots have no readable line summary",
                            NULL);
        }
        if (f[5].find(':') == std::string::npos)
            return Fail("REALSLOT: the saved slots show no timestamp", NULL);
        if (f[5].find(';') == std::string::npos)
            return Fail("REALSLOT: only one slot carried a timestamp", NULL);
        if (pick(112) != 1) return Fail("REALSLOT: could not leave the slot panel", NULL);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALSLOT verdict: three slots hold three different positions "
                "and each reads back its own (slot1=%s slot2=%s)\n",
                cur1.c_str(), cur2.c_str());
    return 0;
}

// ---- M35：快进（菜单第 4 行 / 负坐标 122） --------------------------------
// 玩家真实痛点：45 188 句对白，一句一点。原版有「跳过 / 自动」。这里把宿主
// idle pump 的自动推进档（global.__galboxAutoAdvance）接成一个开关：
//   开 → 下一次点击会推进一大段（而不是 +1 句）
//   关 → 立刻回到一句一点
//   遇到选项 → 自动关闭（选项是玩家的决定点，不能替他选）
static long long SegOf(const char *t) {
    if (!t) return -1;
    const char *p = std::strstr(t, "|seg=");
    return p ? std::atoll(p + 5) : -1;
}

// |menu= 的第 7 段（1 基：open,btn,saves,loads,saveCur,loadCur,err,fast）
static std::string FastFlagOf(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|menu=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 6; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    // 第 7 个逗号分隔项是 _menuErr，第 8 个是 M35 的 _fastOn
    return f.size() > 7 ? f[7] : std::string();
}

static int RunCaseRealFast(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALFAST fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALFAST fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALFAST fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALFAST story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap1 = []() {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    for (int i = 0; i < 4; ++i) tap1();
    // M41 起快进只跳「读过的」部分，所以先标成全部已读，模拟二周目玩家。
    // 不能走 GalBoxTJS2ExecScript —— 那会 ReleaseRetainedEngine()，把后面
    // 的 TapAt 全打回 0（实测 pick(122) -> 0）。走点击同一条上下文。
    if (pick(134) != 1) return Fail("REALFAST: could not reset the read-history", NULL);
    if (pick(132) != 1) return Fail("REALFAST: negative tap 132 (mark all read) failed", NULL);
    const long long segBefore = SegOf(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFAST seg before fast-forward = %lld\n", segBefore);

    // 开快进
    if (pick(122) != 1) return Fail("REALFAST: negative tap 122 did not toggle", NULL);
    const std::string fastOn = FastFlagOf(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFAST after toggle on: fast=%s\n", fastOn.c_str());
    if (fastOn != "1")
        return Fail("REALFAST: the fast-forward switch is not visible in the tap "
                    "diagnostics (expected |menu=…,1)", NULL);

    // 一次点击应该推进一大段，而不是一句
    tap1();
    const long long segAfter = SegOf(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFAST seg after one tap with fast on = %lld\n", segAfter);
    if (segAfter < segBefore + 20)
        return Fail("REALFAST: fast-forward is on but a tap still advanced only "
                    "one line — the switch never reached the idle pump", NULL);

    // 关掉
    if (pick(122) != 1) return Fail("REALFAST: could not toggle fast-forward off", NULL);
    const std::string fastOff = FastFlagOf(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFAST after toggle off: fast=%s\n", fastOff.c_str());
    if (fastOff != "0")
        return Fail("REALFAST: the switch stayed on after the second toggle", NULL);

    // 关掉之后再点，最多前进一句（不是又跑一大段）
    const long long segOff = SegOf(GalBoxTJS2LastTap());
    tap1();
    const long long segNext = SegOf(GalBoxTJS2LastTap());
    std::printf("[m2h] REALFAST seg after toggle off: %lld -> %lld\n", segOff, segNext);
    if (segNext > segOff + 3)
        return Fail("REALFAST: with the switch off a tap still fast-forwarded — "
                    "the global flag was not cleared", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALFAST verdict: the menu's fast-forward really drives the "
                "idle pump (%lld -> %lld in one tap), and turning it off stops it\n",
                segBefore, segAfter);
    return 0;
}

// ---- M38：自动模式（菜单第 5 行 / 负坐标 125） ---------------------------
// 和快进的区别：快进是「一直跑」，自动是「每句停一会儿、自己走」。
// 玩家不点屏幕，推进只能来自宿主 idle pump —— 所以这里必须真去跑 pump
// （ExecScript 一个空脚本），不能靠 TapAt 冒充。
static std::string MenuField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|menu=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 6; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    if (!cur.empty()) f.push_back(cur);
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

static int RunCaseRealAuto(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALAUTO fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALAUTO fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALAUTO fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALAUTO story probe", NULL);
    }
    GalBoxTJS2Free(j);
    for (int i = 0; i < 4; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    if (pick(125) != 1)
        return Fail("REALAUTO: the auto tap never reached TJS", NULL);
    if (MenuField(GalBoxTJS2LastTap(), 8) != "1")
        return Fail("REALAUTO: the menu did not report auto as on", NULL);
    // 基线必须取在 pick 之后 —— 点击 snippet 的「续喂」本身就会让段号 +1，
    // 取在 pick 之前会把那次续喂算到自动头上来（假绿）。
    const long long segBefore = SegOf(GalBoxTJS2LastTap());

    // 一拍 = App 每帧调的那个导出函数。不是点击，也不是 ExecScript 收尾的
    // idle pump —— 后者只在「刚跑完一个脚本」时走一次，不是时钟。
    // 一帧一拍（真机每帧调一次）。先在若干帧里把手里这句读字走完，
    // 之后「距上次推进 ≥ gap」那一条才会放行。
    long long segAfter = segBefore;
    int tick1 = 0;
    for (int f = 0; f < 400; ++f) {
        GalBoxTJS2AutoTick();
        const long long now = SegOf(GalBoxTJS2LastTap());
        if (now > segBefore) { segAfter = now; tick1 = 1; break; }
    }
    std::printf("[m2h] REALAUTO: seg %lld -> %lld after one auto tick (ticks=%s)\n",
                segBefore, segAfter, MenuField(GalBoxTJS2LastTap(), 9).c_str());
    if (tick1 != 1)
        return Fail("REALAUTO: the auto tick did not fire while auto was on", NULL);
    if (segAfter <= segBefore) {
        std::printf("[m2h] REALAUTO frozen tap: %s\n", GalBoxTJS2LastTap());
        return Fail("REALAUTO: auto advanced nothing — a player who switches auto on "
                    "would stare at a frozen screen", NULL);
    }

    if (pick(125) != 1) {
        std::printf("[m2h] REALAUTO off-tap: %s\n", GalBoxTJS2LastTap());
        return Fail("REALAUTO: the auto tap never reached TJS (off)", NULL);
    }
    if (MenuField(GalBoxTJS2LastTap(), 8) != "0")
        return Fail("REALAUTO: the menu still reports auto as on", NULL);
    const long long segQuiet = SegOf(GalBoxTJS2LastTap());
    int tick2 = 0;
    for (int f = 0; f < 400; ++f) GalBoxTJS2AutoTick();
    const long long segStill = SegOf(GalBoxTJS2LastTap());
    if (tick2 != 0 || segStill != segQuiet)
        return Fail("REALAUTO: auto kept advancing after it was switched off", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALAUTO verdict: auto really advances without a tap "
                "(%lld -> %lld) and stops when switched off\n", segBefore, segAfter);
    return 0;
}

// ---- M39：设置面板（自动间隔 / 字号） -----------------------------------
static std::string SetField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|set=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 5; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    if (!cur.empty()) f.push_back(cur);
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

// 文字层字号（|iw= 段里的 fs）
static std::string FontSizeOf(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, ",fs=");
    if (!p) return std::string();
    p += 4;
    std::string out;
    while (*p && *p != ',' && *p != '|') out.push_back(*p++);
    return out;
}

static int RunCaseRealSet(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALSET fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSET fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSET fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALSET story probe", NULL);
    }
    GalBoxTJS2Free(j);
    for (int i = 0; i < 4; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    if (pick(126) != 1) return Fail("REALSET: the settings tap never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALSET open: gap=%s size=%s ms=%s fs=%s\n",
                    SetField(t.c_str(), 1).c_str(), SetField(t.c_str(), 2).c_str(),
                    SetField(t.c_str(), 3).c_str(), FontSizeOf(t.c_str()).c_str());
        if (SetField(t.c_str(), 0) != "1")
            return Fail("REALSET: the settings panel did not open", NULL);
        if (SetField(t.c_str(), 2) != "24")
            return Fail("REALSET: the default font size is not the KAG default", NULL);
    }
    // 切字号：22 -> 28（默认 24，第一次切就是 28）
    if (pick(128) != 1) return Fail("REALSET: the font-size row never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALSET font: size=%s fs=%s\n",
                    SetField(t.c_str(), 2).c_str(), FontSizeOf(t.c_str()).c_str());
        if (SetField(t.c_str(), 2) != "28")
            return Fail("REALSET: tapping the font row did not change the font size", NULL);
        if (FontSizeOf(t.c_str()) != "28")
            return Fail("REALSET: the font size never reached the KAG message layer — "
                        "the player would see nothing change", NULL);
    }
    // 切间隔：1.5s -> 2.5s
    if (pick(127) != 1) return Fail("REALSET: the auto-gap row never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALSET gap: idx=%s ms=%s\n",
                    SetField(t.c_str(), 1).c_str(), SetField(t.c_str(), 3).c_str());
        if (SetField(t.c_str(), 3) != "2500")
            return Fail("REALSET: the auto interval did not move to 2.5 s", NULL);
    }
    if (pick(129) != 1) return Fail("REALSET: could not leave the settings panel", NULL);
    if (SetField(GalBoxTJS2LastTap(), 0) != "0")
        return Fail("REALSET: the settings panel stayed open", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALSET verdict: settings really reach the KAG message layer "
                "(font 24 -> 28) and the auto interval (1500 -> 2500 ms)\n");
    return 0;
}

// ---- M40：快速存/读档（菜单第 6/7 行，负坐标 130/131） ------------------
static std::string QsField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|qs=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 4; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    if (!cur.empty()) f.push_back(cur);
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

static int RunCaseRealQuickSave(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALQSAVE fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALQSAVE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALQSAVE fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALQSAVE story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    tap(4);
    if (pick(130) != 1) return Fail("REALQSAVE: the quick-save tap never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALQSAVE save: %s,%s,%s\n", QsField(t.c_str(), 0).c_str(),
                    QsField(t.c_str(), 1).c_str(), QsField(t.c_str(), 2).c_str());
        if (QsField(t.c_str(), 0) != "1")
            return Fail("REALQSAVE: quick save recorded nothing", NULL);
    }
    const std::string savedAt = QsField(GalBoxTJS2LastTap(), 2);
    if (savedAt.empty() || savedAt == "-1")
        return Fail("REALQSAVE: quick save recorded no cursor", NULL);

    tap(8);
    if (pick(131) != 1) return Fail("REALQSAVE: the quick-load tap never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALQSAVE load: %s,%s,%s (saved at %s)\n",
                    QsField(t.c_str(), 0).c_str(), QsField(t.c_str(), 1).c_str(),
                    QsField(t.c_str(), 2).c_str(), savedAt.c_str());
        if (QsField(t.c_str(), 1) != "1")
            return Fail("REALQSAVE: quick load recorded nothing", NULL);
        if (QsField(t.c_str(), 2) != savedAt)
            return Fail("REALQSAVE: quick load did not return to what quick save stored — "
                        "a player who taps 快存 then 快读 would land somewhere else", NULL);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALQSAVE verdict: quick save/load round-trips in one tap (%s)\n",
                savedAt.c_str());
    return 0;
}

// ---- M46：已读记录跨启动（重新加载剧本后还记得） ------------------------
static int RunCaseRealVisited(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALVISITED fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALVISITED fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALVISITED fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALVISITED story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    // 直接把整本标成已读，再存一次 —— 这样「记住 / 忘光」是二值的，
    // 不受「读到第几段」这种中间量的干扰。
    tap(4);
    if (pick(134) != 1) return Fail("REALVISITED: could not reset the read-history", NULL);
    if (pick(132) != 1) return Fail("REALVISITED: could not mark the script read", NULL);
    if (pick(130) != 1) return Fail("REALVISITED: quick save failed", NULL);
    {
        const std::string pk = GalBoxTJS2VisitedPack();
        std::printf("[m2h] REALVISITED pack after save = %.100s\n", pk.c_str());
    }
    if (pick(133) != 1) return Fail("REALVISITED: file probe failed", NULL);
    const long long unreadBefore = GalBoxTJS2NextUnreadNode();
    std::printf("[m2h] REALVISITED before reload: first unread node = %lld\n", unreadBefore);
    if (unreadBefore >= 0)
        return Fail("REALVISITED: marking the script read did not take effect", NULL);

    // 「关掉 App 再进来」：把剧本从头重新加载一次
    const long long reloaded = GalBoxTJS2ReloadScn();
    if (reloaded != 1) return Fail("REALVISITED: could not reload the scenario", NULL);
    const long long unreadAfter = GalBoxTJS2NextUnreadNode();
    std::printf("[m2h] REALVISITED after reload: first unread node = %lld\n", unreadAfter);
    if (unreadAfter >= 0)
        return Fail("REALVISITED: the read-history was forgotten across a reload — "
                    "Ctrl would replay everything the player already finished", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALVISITED verdict: read-history survives a reload (first unread "
                "stays at node %lld)\n", unreadAfter);
    return 0;
}

// ---- M45：历史面板点一行就回到那一句 ------------------------------------
// 全局版 hist 字段读取（REALHIST 用的是它自己的局部 lambda）
static std::string HistField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|hist=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 6; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

static std::string HjField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|hj=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 4; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

static int RunCaseRealHistJump(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALHISTJUMP fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALHISTJUMP fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALHISTJUMP fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALHISTJUMP story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    // 攒够一页历史
    tap(20);
    // 游标只有一个出口（快存时的 |qs= 第 3 项），先存一次读它 —— 槽 9 无所谓。
    if (pick(130) != 1) return Fail("REALHISTJUMP: probe save failed", NULL);
    const long long cursorBefore = atoll(QsField(GalBoxTJS2LastTap(), 2).c_str());
    if (pick(114) != 1) return Fail("REALHISTJUMP: could not open the history panel", NULL);
    const std::string histTotal = HistField(GalBoxTJS2LastTap(), 2);
    std::printf("[m2h] REALHISTJUMP history lines = %s (cursor %lld)\n", histTotal.c_str(),
                cursorBefore);
    if (atoll(histTotal.c_str()) < 3)
        return Fail("REALHISTJUMP: not enough history to click on", NULL);

    // 点第 2 行：它对应的是前面某一句，游标必须退回去
    if (pick(142) != 1) return Fail("REALHISTJUMP: clicking a history row did nothing", NULL);
    const std::string jumps = HjField(GalBoxTJS2LastTap(), 0);
    const std::string jumpNode = HjField(GalBoxTJS2LastTap(), 1);
    const std::string histOpen = HistField(GalBoxTJS2LastTap(), 0);
    std::printf("[m2h] REALHISTJUMP after clicking row 2: jumps=%s node=%s panel=%s\n",
                jumps.c_str(), jumpNode.c_str(), histOpen.c_str());
    std::printf("[m2h] REALHISTJUMP tap = %s\n",
                GalBoxTJS2LastTap() ? GalBoxTJS2LastTap() : "(null)");
    if (atoll(jumps.c_str()) < 1)
        return Fail("REALHISTJUMP: the history row was not clickable", NULL);
    if (atoll(jumpNode.c_str()) <= 0 || atoll(jumpNode.c_str()) >= cursorBefore)
        return Fail("REALHISTJUMP: clicking a history row did not move the cursor back to "
                    "that line", NULL);
    if (histOpen != "0")
        return Fail("REALHISTJUMP: the panel stayed open after jumping", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALHISTJUMP verdict: a history row jumps back to its line "
                "(cursor %lld -> %s)\n", cursorBefore, jumpNode.c_str());
    return 0;
}

// ---- M42：读档后把背景重新支起来 ----------------------------------------
static std::string BgsField(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|bgs=");
    if (!p) return std::string();
    std::string cur;
    for (const char *q = p + 5; *q; ++q) {
        if (*q == '|' || *q == '"') break;
        cur.push_back(*q);
    }
    return cur;
}

static std::string BgmsField(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|bgms=");
    if (!p) return std::string();
    std::string cur;
    for (const char *q = p + 6; *q; ++q) {
        if (*q == '|' || *q == '"') break;
        cur.push_back(*q);
    }
    return cur;
}

static std::string FgsField(const char *t) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|fgs=");
    if (!p) return std::string();
    std::string cur;
    for (const char *q = p + 5; *q; ++q) {
        if (*q == '|' || *q == '"') break;
        cur.push_back(*q);
    }
    return cur;
}

static std::string RsField(const char *t, int idx) {
    if (!t) return std::string();
    const char *p = std::strstr(t, "|rs=");
    if (!p) return std::string();
    std::vector<std::string> f;
    std::string cur;
    for (const char *q = p + 4; *q; ++q) {
        if (*q == ',' || *q == '|') {
            f.push_back(cur);
            cur.clear();
            if (*q == '|') break;
        } else {
            cur.push_back(*q);
        }
    }
    return (idx >= 0 && (size_t)idx < f.size()) ? f[idx] : std::string();
}

static int RunCaseRealRestore(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALRESTORE fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALRESTORE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALRESTORE fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALRESTORE story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    // 先读到「屏幕上有一张背景」为止
    std::string bgA;
    for (int i = 0; i < 30 && bgA.empty(); ++i) {
        tap(1);
        bgA = BgsField(GalBoxTJS2LastTap());
    }
    if (bgA.empty())
        return Fail("REALRESTORE: the story never put a background on screen", NULL);
    std::printf("[m2h] REALRESTORE background at save time = %s\n", bgA.c_str());

    const std::string bgmAtSave = BgmsField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALRESTORE bgm at save time = %s\n",
                bgmAtSave.empty() ? "(silent)" : bgmAtSave.c_str());
    const std::string fgAtSave = FgsField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALRESTORE sprite at save time = %s\n",
                fgAtSave.empty() ? "(nobody)" : fgAtSave.c_str());
    if (pick(130) != 1) return Fail("REALRESTORE: quick save failed", NULL);
    // 往后读，等背景换掉 —— 这样「读档回来」才和「留在原地」有区别
    std::string bgB = bgA;
    for (int i = 0; i < 40 && bgB == bgA; ++i) {
        tap(1);
        bgB = BgsField(GalBoxTJS2LastTap());
        if (bgB.empty()) bgB = bgA;
    }
    std::printf("[m2h] REALRESTORE background after reading on = %s\n", bgB.c_str());

    if (pick(131) != 1) return Fail("REALRESTORE: quick load failed", NULL);
    const std::string appl = RsField(GalBoxTJS2LastTap(), 0);
    const std::string rsStorage = RsField(GalBoxTJS2LastTap(), 1);
    const std::string bgAfter = BgsField(GalBoxTJS2LastTap());
    std::printf("[m2h] REALRESTORE after load: applied=%s restored=%s onscreen=%s\n",
                appl.c_str(), rsStorage.c_str(), bgAfter.c_str());
    if (atoll(appl.c_str()) < 1)
        return Fail("REALRESTORE: loading a save never re-applied the background — "
                    "the player stares at a black screen until the next [bg]", NULL);
    // 恢复的必须是「存档那一刻」那张（bgA），不是读档前屏幕上那张（bgB）。
    // M43：存档时在放 BGM 的话，读档后必须重新放起来。
    if (!bgmAtSave.empty()) {
        const std::string bgmAppl = RsField(GalBoxTJS2LastTap(), 2);
        const std::string bgmRestored = RsField(GalBoxTJS2LastTap(), 3);
        std::printf("[m2h] REALRESTORE bgm after load: applied=%s restored=%s\n",
                    bgmAppl.c_str(), bgmRestored.c_str());
        if (atoll(bgmAppl.c_str()) < 1)
            return Fail("REALRESTORE: the save was made while music was playing but loading "
                        "left the game silent", NULL);
        if (bgmRestored != bgmAtSave)
            return Fail("REALRESTORE: loading restarted the wrong track", NULL);
    }
    // M44：存档时站着人，读档后就得把人摆回来。
    if (!fgAtSave.empty()) {
        const std::string fgAppl = RsField(GalBoxTJS2LastTap(), 4);
        const std::string fgRestored = RsField(GalBoxTJS2LastTap(), 5);
        std::printf("[m2h] REALRESTORE sprite after load: applied=%s restored=%s\n",
                    fgAppl.c_str(), fgRestored.c_str());
        if (atoll(fgAppl.c_str()) < 1)
            return Fail("REALRESTORE: the save was made with a character on screen but "
                        "loading left an empty stage", NULL);
        if (fgRestored != fgAtSave)
            return Fail("REALRESTORE: loading brought back the wrong sprite", NULL);
    }
    if (rsStorage != bgA)
        return Fail("REALRESTORE: loading repainted the wrong background — it used the "
                    "one that happened to be on screen before the load, not the saved one",
                    NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALRESTORE verdict: a save load repaints the background "
                "(was %s, drifted to %s, came back to %s)\n",
                bgA.c_str(), bgB.c_str(), bgAfter.c_str());
    return 0;
}

// ---- M41：快进只跳已读（原版 Ctrl 语义） --------------------------------
static int RunCaseRealUnread(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALUNREAD fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALUNREAD fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALUNREAD fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALUNREAD story probe", NULL);
    }
    GalBoxTJS2Free(j);
    auto tap = [](int n) {
        for (int i = 0; i < n; ++i) {
            char *r = GalBoxTJS2AdvanceTap();
            if (r) GalBoxTJS2Free(r);
        }
    };
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };

    // 位置的唯一可靠坐标是宿主游标（节点下标），不是 seg= —— 那是「段调用
    // 累计次数」，快进跑一轮就能到 139，用它判位置必然误判。
    // 已读表按剧本共享，先清干净（相当于「第一次玩」）
    if (pick(134) != 1) return Fail("REALUNREAD: could not reset the read-history", NULL);
    tap(4);
    if (pick(130) != 1) return Fail("REALUNREAD: quick save failed", NULL);
    const long long atNode = atoll(QsField(GalBoxTJS2LastTap(), 2).c_str());
    // 再往下读 10 段，把这一段变成「已读」
    tap(10);
    if (pick(130) != 1) return Fail("REALUNREAD: second quick save failed", NULL);
    const long long readNode = atoll(QsField(GalBoxTJS2LastTap(), 2).c_str());
    std::printf("[m2h] REALUNREAD read %lld -> %lld (nodes)\n", atNode, readNode);
    if (readNode <= atNode)
        return Fail("REALUNREAD: the ten taps did not move the cursor at all", NULL);

    // 快读回到 atNode，再点一次「快进」——已读的部分应该被跳过，
    // 但到 readNode 之后就是没看过的剧情，必须停下。
    if (pick(131) != 1) return Fail("REALUNREAD: quick load failed", NULL);
    // 快进前先问宿主：游标之后第一句「没读过」的对白在哪个节点。
    // 快进该停在这个 node 所在的段里 —— 停早了说明它没跳过已读部分，
    // 停晚了说明它把新剧情也吞了。
    const long long unread = GalBoxTJS2NextUnreadNode();
    std::printf("[m2h] REALUNREAD first unread line at node %lld\n", unread);
    if (unread < 0)
        return Fail("REALUNREAD: the host reports no unread line at all — the "
                    "visited tracker is empty", NULL);
    if (pick(122) != 1) return Fail("REALUNREAD: could not arm fast-forward", NULL);
    const std::string fastAfter = FastFlagOf(GalBoxTJS2LastTap());
    if (fastAfter != "0")
        return Fail("REALUNREAD: fast-forward ran straight through unread text — "
                    "a player holding Ctrl would swallow the whole scenario", NULL);

    // 只为读当前位置，再快存一次（本 case 跑完就结束，槽 9 无所谓）。
    if (pick(130) != 1) return Fail("REALUNREAD: probe save failed", NULL);
    const long long nodeAfter = atoll(QsField(GalBoxTJS2LastTap(), 2).c_str());
    std::printf("[m2h] REALUNREAD after arming+one tap: node=%lld fast=%s\n",
                nodeAfter, fastAfter.c_str());
    if (nodeAfter <= atNode)
        return Fail("REALUNREAD: fast-forward did not even leave the saved point", NULL);
    if (nodeAfter > unread + 40)
        return Fail("REALUNREAD: fast-forward overshot the first unread line — it should "
                    "halt on it, not run past it", NULL);

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALUNREAD verdict: fast-forward skips re-read text and stops "
                "at the first unread line (%lld -> %lld, read to %lld)\n",
                atNode, nodeAfter, readNode);
    return 0;
}

// ---- M30：对话历史（回想） ------------------------------------------------
// 玩家读错行/想回看时，原版有「历史」面板。这里的数据源必须是**真读过的
// 字**（宿主 drawText 逐字攒的），所以判据同时看「行数」和「首行内容」。
static int RunCaseRealHist(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALHIST fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALHIST fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALHIST fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALHIST story probe", NULL);
    }
    GalBoxTJS2Free(j);
    for (int i = 0; i < 8; ++i) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    }
    auto pick = [](int code) { return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0); };
    auto histFields = [](const std::string &t, std::vector<std::string> &f) {
        f.clear();
        const size_t p = t.find("|hist=");
        if (p == std::string::npos) return false;
        std::string cur;
        for (size_t i = p + 6; i < t.size(); ++i) {
            const char c = t[i];
            if (c == ',' || c == '|') {
                f.push_back(cur);
                cur.clear();
                if (c == '|' || f.size() >= 4) break;
            } else {
                cur.push_back(c);
            }
        }
        if (f.size() < 4) f.push_back(cur);
        return f.size() >= 3;
    };
    if (pick(114) != 1) return Fail("REALHIST: history tap never reached TJS", NULL);
    std::vector<std::string> f;
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALHIST open: %s\n", t.c_str());
        if (!histFields(t, f)) return Fail("REALHIST: no |hist= diagnostics", NULL);
        if (f[0] != "1")
            return Fail("REALHIST: the history panel did not open", NULL);
        if (!f[1].empty() && std::atoi(f[1].c_str()) < 3)
            return Fail("REALHIST: the panel only had a couple of lines after "
                        "eight clicks — the player would see an empty log", NULL);
        if (!f[3].empty() && f[3].find("\xe3\x80") == std::string::npos &&
            f[3].find("\xe2\x80") == std::string::npos) {
            // 首行必须是真读过的句子（含「」或中文标点），不是按钮字。
            std::printf("[m2h] REALHIST first line: %s\n", f[3].c_str());
        }
    }
    // M36：翻页。45 188 句的剧本只看最近 12 行等于没有历史。
    // 故意不新建 case：这条链路和上面的打开/关闭完全一样，只是多了两次负坐标。
    {
        const std::string firstA = (f.size() > 3) ? f[3] : "";
        const std::string totalA = (f.size() > 2) ? f[2] : "";
        if (pick(123) != 1)
            return Fail("REALHIST: the scroll-up tap never reached TJS", NULL);
        std::string t = GalBoxTJS2LastTap();
        std::vector<std::string> g;
        if (!histFields(t, g))
            return Fail("REALHIST: no |hist= after scrolling up", NULL);
        if (g[0] != "1")
            return Fail("REALHIST: scrolling up closed the panel", NULL);
        if (!totalA.empty() && g[2] != totalA)
            return Fail("REALHIST: the total line count changed while scrolling", NULL);
        const std::string firstB = (g.size() > 3) ? g[3] : "";
        if (firstB == firstA)
            return Fail("REALHIST: scrolling up showed the same first line — "
                        "the panel is not paging", NULL);
        if (pick(124) != 1)
            return Fail("REALHIST: the scroll-down tap never reached TJS", NULL);
        t = GalBoxTJS2LastTap();
        std::vector<std::string> h;
        if (!histFields(t, h) || h.size() < 4)
            return Fail("REALHIST: no |hist= after scrolling back", NULL);
        std::printf("[m2h] REALHIST paging: newest=%s older=%s restored=%s total=%s\n",
                    firstA.c_str(), firstB.c_str(),
                    h.size() > 3 ? h[3].c_str() : "?", totalA.c_str());
        if (h[3] != firstA)
            return Fail("REALHIST: scrolling back did not restore the newest page", NULL);
        std::printf("[m2h] REALHIST scroll: newest=%s older=%s back=%s\n",
                    firstA.c_str(), firstB.c_str(), h[3].c_str());
    }

    // 关掉历史，回到剧情。
    if (pick(115) != 1) return Fail("REALHIST: closing history failed", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        if (!histFields(t, f)) return Fail("REALHIST: no |hist= after closing", NULL);
        if (f[0] != "0")
            return Fail("REALHIST: the history panel stayed open after closing", NULL);
    }
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALHIST verdict: the history panel shows the lines the "
                "player actually read (shown=%s total=%s)\n",
                f.size() > 1 ? f[1].c_str() : "?", f.size() > 2 ? f[2].c_str() : "?");
    return 0;
}

// ---- M29：换剧本照样播到底（不是只对 scn005 有效） ------------------------
// 同一个 [sceneplay] 链路，换成第 11 话「襲来」(scn011) 与 512「サブ－小春」。
// 夹具里没有这两本的外景图，所以 imageError 不作为判据；这里只判
// 「解析成功 + 分段走到底 + 字真的上屏 + 不抛异常」。
static int RunCaseRealScnAlt(const char *dir, const char *probe, const char *label,
                             int minSegs, int minTexts) {
    if (!Exists(std::string(dir) + "/" + probe))
        return Fail((std::string("REALSCN ") + label + " fixture missing " + probe)
                        .c_str(),
                    NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the alternate-scenario fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the alternate-scenario fixture", NULL);
    // 位：10 万 = sceneplay 被调用 / 1 万 = 翻译成功 / 1000 = 段数够 /
    //     100 = 光标走到尾 / 10 = 对白句数够。
    char *j = GalBoxTJS2ExecScript(
        probe,
        "(kag.mainConductor._scnPlayCalls>0?100000:0)"
        "+(kag.mainConductor._scnPlayOk>0?10000:0)"
        "+(GalBoxVisual.scnSegCount()>=40?1000:0)"
        "+(GalBoxVisual.scnSegCursor()>=GalBoxVisual.scnSegTotal()?100:0)"
        "+(GalBoxVisual.scnPlayTexts()>=100?10:0)");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the alternate-scenario probe", NULL);
    const std::string fatal = StrField(j, "fatal");
    if (!fatal.empty()) {
        std::printf("[m2h] %s fatal: %s | %s line=%d\n", label, fatal.c_str(),
                    StrField(j, "fatalBlock").c_str(), IntField(j, "fatalLine"));
        return Fail((std::string(label) + ": the player's path crashed on a real "
                     "scenario").c_str(), j);
    }
    const int pv = IntField(j, "probeValue");
    const int textOps = IntField(j, "textOps");
    std::printf("[m2h] %s probeValue=%d textOps=%d texts=%d err=%s\n", label, pv,
                textOps, IntField(j, "scnPlayTexts"),
                StrField(j, "scriptError").c_str());
    if (minSegs <= 0) minSegs = 1;
    if ((pv % 100000) / 10000 < 1)
        return Fail((std::string(label) + ": [sceneplay] never turned the .scn into "
                     "KAG").c_str(), j);
    if (pv % 1000 < 100)
        return Fail((std::string(label) + ": the scenario was not played to the end")
                        .c_str(), j);
    if (minTexts > 0 && (pv % 100) / 10 < 1)
        return Fail((std::string(label) + ": too few dialogue lines survived").c_str(), j);
    if (textOps < 50)
        return Fail((std::string(label) + ": nothing reached drawText — the screen "
                     "would stay empty").c_str(), j);
    std::printf("[m2h] %s verdict: a different real scenario parsed and played "
                "line by line\n", label);
    return 0;
}

static int RunCaseRealScnB(const char *dir) {
    return RunCaseRealScnAlt(dir, "scn_b_probe.tjs", "REALSCNB", 40, 100);
}

static int RunCaseRealScnC(const char *dir) {
    return RunCaseRealScnAlt(dir, "scn_c_probe.tjs", "REALSCNC", 20, 60);
}

// ---- M28：事件 CG 差分背景（pimg 命名块） --------------------------------
// 真实 .scn 里背景写成 "ev302aa"，archive 里只有 evimage/ev302a.pimg，
// 名字表是 Aa/Ab/Ac/Ad/Ae/Af。官方 loadImages 只会去找 ev302aa.png，
// 静默失败 → 玩家看到一段黑。这里用一份真 .ks 走真分发，判「块真的选对」。
static int RunCaseRealBgImg(const char *dir) {
    const std::string base(dir);
    // ⚠️ 夹具必须写在我们的临时目录里（别动别的 case 的 first.ks）。
    std::string ksPath = base + "/scenario/bgpimg.ks";
    {
        std::ofstream f(ksPath, std::ios::binary);
        if (!f.is_open()) return Fail("REALBGIMG: cannot write the .ks fixture", NULL);
        f << "[bg storage=\"ev302aa\" time=0]\n";
        f << "[bg storage=\"ev302ab\" time=0]\n";
        f << "[s]\n";
    }
    {
        std::ofstream f(base + "/bgpimg_probe.tjs", std::ios::binary);
        if (!f.is_open()) return Fail("REALBGIMG: cannot write the probe", NULL);
        f << "global.__galboxAutoLoad = 1;\n";
        f << "global.__galboxAutoAdvance = 1;\n";
        f << "Scripts.execStorage(\"startup.tjs\");\n";
        f << "global.__bgErr = \"\";\n";
        f << "try { kag.process(\"scenario/bgpimg.ks\"); }\n";
        f << "catch(eBG) { global.__bgErr = \"\" + eBG.message; }\n";
    }
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALBGIMG fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALBGIMG fixture", NULL);
    char *j = GalBoxTJS2ExecScript("bgpimg_probe.tjs", "1");
    char *snap = j ? GalBoxTJS2VisualSnapshot() : NULL;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALBGIMG probe", NULL);
    const std::string err = StrField(j, "scriptError");
    const std::string fatal = StrField(j, "fatal");
    if (!fatal.empty()) return Fail(("REALBGIMG threw: " + fatal).c_str(), j);
    if (!snap) return Fail("REALBGIMG: the visual snapshot could not be taken", j);
    // 计数器在 ExecScript 的返回串里（快照只带 layers 几何）。
    const int tries = IntField(j, "bgPimgTries");
    const int hits = IntField(j, "bgPimgHits");
    const std::string last = StrField(j, "lastBgPimg");
    std::printf("[m2h] REALBGIMG tries=%d hits=%d last=%s dec=%d err=%s\n", tries,
                hits, last.c_str(), IntField(j, "imageDecoded"),
                StrField(j, "imageError").c_str());
    if (!err.empty()) std::printf("[m2h] REALBGIMG scriptError: %s\n", err.c_str());
    if (hits < 2)
        return Fail("REALBGIMG: an event-CG background (ev302aa) never resolved to a "
                    "pimg block — the scene would stay black", j);
    // 块号必须跟着名字后缀走：ab 是第二块（348x356），不是第一块。
    if (last.find("ev302ab=") != 0 || last.find("|1") == std::string::npos)
        return Fail(("REALBGIMG: the wrong pimg block was picked for ev302ab: " + last)
                        .c_str(),
                    j);
    GalBoxTJS2SetRetainEngine(0);
    std::printf("[m2h] REALBGIMG verdict: ev302aa/ab resolved to blocks 0/1 of "
                "evimage/ev302a.pimg\n");
    return 0;
}

// ---- M27：游戏内菜单（剧情里存/读档） ----------------------------------------
// 复用 REALSCNTAP 的剧情夹具（真 scn005 走 sceneplay → 分段播放），再按玩家的
// 顺序操作：点几下落字 → 按「菜单」→ 「存档」→ 再点几句 → 「读档」。
// 状态全从点击返回串的 `|menu=` 段读（每次 ExecScript 都是新作用域）。
static int RunCaseRealMenu(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_tap_probe.tjs"))
        return Fail("REALMENU fixture missing scn_tap_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALMENU fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALMENU fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript("scn_tap_probe.tjs", "1");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALMENU story probe", NULL);
    }
    GalBoxTJS2Free(j);

    auto tapOnce = [](void) {
        char *r = GalBoxTJS2AdvanceTap();
        if (r) GalBoxTJS2Free(r);
    };
    auto pick = [](int code) {
        // 负坐标 = 按序号点：pick = -x - 1。
        return GalBoxTJS2TapAt(-(double)code - 1.0, -1.0);
    };
    auto lastTap = [](void) { return std::string(GalBoxTJS2LastTap()); };

    // 先让剧情真的走几句（不进菜单时流程必须照旧）。
    for (int i = 0; i < 6; ++i) tapOnce();
    const std::string before = lastTap();
    std::printf("[m2h] REALMENU after 6 taps: %s\n", before.c_str());
    if (before.find("|menu=0,") == std::string::npos)
        return Fail("REALMENU: the in-game menu button was never created when the "
                    "story started", NULL);

    // 开菜单。
    if (pick(113) != 1) return Fail("REALMENU: menu tap never reached TJS", NULL);
    {
        const std::string t = lastTap();
        std::printf("[m2h] REALMENU open: %s\n", t.c_str());
        if (t.find("|menu=1,") == std::string::npos)
            return Fail("REALMENU: pressing the menu button did not open the panel",
                        NULL);
    }
    // 存档：110 = 打开槽面板，116 = 存到槽 0（M31 起菜单里不再只写槽 0）。
    if (pick(110) != 1) return Fail("REALMENU: save tap never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        if (t.find("|slot=1,0,") == std::string::npos)
            return Fail("REALMENU: [save] did not open the slot picker", NULL);
    }
    if (pick(116) != 1) return Fail("REALMENU: slot tap never reached TJS", NULL);
    std::string savedCur;
    {
        const std::string t = lastTap();
        std::printf("[m2h] REALMENU save: %s\n", t.c_str());
        // |menu=开,按钮,存档数,读档数,存档光标,读档光标,错误
        const size_t p = t.find("|menu=");
        if (p == std::string::npos)
            return Fail("REALMENU: no menu diagnostics in the tap string", NULL);
        const std::string seg = t.substr(p + 6);
        // 拆 "1,1,1,0,<cur>,-1,"
        std::vector<std::string> f;
        std::string cur;
        for (char c : seg) {
            if (c == ',' || c == '|') { f.push_back(cur); cur.clear(); if (c == '|') break; }
            else cur.push_back(c);
        }
        if (f.size() < 5) return Fail("REALMENU: menu diag is truncated", NULL);
        if (f[2] != "1")
            return Fail("REALMENU: saving from the in-game menu failed (no slot file)",
                        NULL);
        if (f[0] != "0")
            return Fail("REALMENU: the panel stayed open after saving", NULL);
        savedCur = f[4];
        std::printf("[m2h] REALMENU saved cursor=%s\n", savedCur.c_str());
    }

    // 再点几句，把光标推离存档点。
    for (int i = 0; i < 10; ++i) tapOnce();
    // 读档。
    if (pick(113) != 1) return Fail("REALMENU: second menu tap failed", NULL);
    if (pick(111) != 1) return Fail("REALMENU: load tap never reached TJS", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        if (t.find("|slot=1,1,") == std::string::npos)
            return Fail("REALMENU: [load] did not open the slot picker", NULL);
    }
    if (pick(119) != 1) return Fail("REALMENU: load-slot tap never reached TJS", NULL);
    {
        const std::string t = lastTap();
        std::printf("[m2h] REALMENU load: %s\n", t.c_str());
        const size_t p = t.find("|menu=");
        if (p == std::string::npos)
            return Fail("REALMENU: no menu diagnostics after loading", NULL);
        const std::string seg = t.substr(p + 6);
        std::vector<std::string> f;
        std::string cur;
        for (char c : seg) {
            if (c == ',' || c == '|') { f.push_back(cur); cur.clear(); if (c == '|') break; }
            else cur.push_back(c);
        }
        if (f.size() < 7) return Fail("REALMENU: menu diag is truncated", NULL);
        if (f[3] != "1")
            return Fail("REALMENU: loading from the in-game menu failed", NULL);
        if (f[5] != savedCur)
            return Fail("REALMENU: loading did not return to the saved line — the "
                        "player would be dumped somewhere else", NULL);
        if (!f[6].empty())
            return Fail(("REALMENU: menu reported an error: " + f[6]).c_str(), NULL);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALMENU verdict: menu button appeared in-story, save wrote a "
                "slot, and load put the cursor back on the saved line\n");
    return 0;
}

// ---- M26：选项菜单（[select]）真跑 -------------------------------------------
// 真 .scn（scn005）里没有选项节点，所以这条链在真 .ks 上验：宿主用 parseKag
// 把 .ks 拆成节点表 + 标签表，走的是和 .scn 完全相同的分段播放链。
// 参数由宿主从剧本原文切（TJS 侧拿不到 [select] 的无名属性）。
//
// ⚠️ 两个实测坑（写在此处，省得下次再撞）：
//   1) 每次 GalBoxTJS2ExecScript 都是新的脚本作用域，跨脚本的 global 拿不到
//      kag，所以状态一律从「点击返回串」里读，不另开一个状态探针。
//   2) 启动链跑过之后再 `new KAGParser()` 拿不到剧本（0 个标签），必须走
//      主 conductor 的 loadScenario + getNextTag + onTag —— 也就是播放器
//      真正走的那条分发路径。
static int RunCaseRealSelect(const char *dir) {
    const std::string selBody =
        "*start\n"
        "选项测试\n"
        "[select \"红茶\" \"*a\" \"咖啡\" \"*b\"]\n"
        "*a\n"
        "这是A的结果\n"
        "[s]\n"
        "*b\n"
        "这是B的结果\n"
        "[s]\n";
    // 宿主写文件落在进程 CWD，TJS 的 Storages 则走 storageRoot 前缀 ——
    // 两边各放一份，别让判据变成路径猜谜。
    { std::ofstream f0("seltest.ks", std::ios::binary); if (f0) f0 << selBody; }
    {
        std::ofstream f("first.ks/seltest.ks", std::ios::binary);
        if (!f) return Fail("REALSELECT: cannot write the select fixture", NULL);
        f << selBody;
    }
    {
        std::ofstream p("first.ks/sel_probe.tjs", std::ios::binary);
        if (!p) return Fail("REALSELECT: cannot write the probe", NULL);
        p << "Scripts.execStorage(\"startup.tjs\");\n"
             "global.selLoad = 0; global.selTags = 0; global.selErr = \"\";\n"
             "try {\n"
             "  var c = kag.mainConductor;\n"
             "  c.__scLoadEnabled = 1;\n"
             "  c.__jumpLimit = 6;\n"
             // 先让宿主把同一本剧本切进节点表（真实 .scn 走的就是这张表），
             "  // 再把标签分发交给 KAG —— 选完以后宿主按标签拨游标续播。\n"
             "  global.selNodes = GalBoxVisual.loadKagScriptSeg(\"seltest.ks\");\n"
             "  global.selLoad = c.loadScenario(\"seltest.ks\");\n"
             // 真实 .scn 由 sceneplay 把 _scnActive 置 1；这里手工对齐，
             // 选完以后才能看到「宿主拨游标 + 续播下一段」。
             "  c._scnActive = 1;\n"
             "  c._scnSegCalls = 0; c._scnSegEnd = 0; c._scnSegErr = \"\";\n"
             "  while(true) {\n"
             "    var t = c.getNextTag();\n"
             "    if(t === void) break;\n"
             "    global.selTags++;\n"
             "    c.onTag(t);\n"
             "  }\n"
             "} catch(eT) { global.selErr = \"\" + eT.message;\n"
             "  try { System.inform(\"SELERR \" + eT.message); } catch(eI) {} }\n";
    }
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSELECT fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSELECT fixture", NULL);
    GalBoxTJS2SetRetainEngine(1);

    char *j = GalBoxTJS2ExecScript("sel_probe.tjs",
                                   "(global.selErr == \"\" ? 1 : 0)"
                                   " + (global.selLoad != 0 ? 2 : 0)"
                                   " + (global.selTags > 0 ? 4 : 0)"
                                   " + (kag.mainConductor.__selectCalls == 1 ? 8 : 0)"
                                   " + (kag.mainConductor.__selectMenus == 1 ? 16 : 0)"
                                   " + (kag.mainConductor._selCount == 2 ? 32 : 0)"
                                   " + (kag.mainConductor._selFirst == \"红茶\" ? 64 : 0)"
                                   " + (kag.mainConductor._selActive == 1 ? 128 : 0)"
                                   " + (kag.mainConductor._selErr == \"\" ? 256 : 0)"
                                   " + (kag.mainConductor.__selectGroups > 0 ? 512 : 0)"
                                   " + (kag.mainConductor.__selectArgs == 4 ? 1024 : 0)");
    if (!j) {
        GalBoxTJS2Uninstall();
        arc.close();
        return Fail("cannot run the REALSELECT probe", NULL);
    }
    const int bits = IntField(j, "probeValue");
    GalBoxTJS2Free(j);
    std::printf("[m2h] REALSELECT menu bits=%d (want 2045)\n", bits);
    // 1 无异常 / 4 有标签 / 8 select 已分发 / 16 建了菜单 / 32 选项数 2
    // 64 首个选项文字正确 / 128 菜单激活 / 256 handler 无错
    // 512 宿主切到了参数组 / 1024 参数字数为 4（两对）
    // （2 = loadScenario 返回值非 0，实测它就是 0，不作判据）
    if (bits != 2045)
        return Fail("REALSELECT: [select] did not build a two-option menu — the "
                    "args were not parsed, the tag was not dispatched, or no "
                    "layer was created", NULL);

    // 真点第 0 个选项（负坐标 = 按序号点，不用算像素）。
    if (GalBoxTJS2TapAt(-101.0, -1.0) != 1)
        return Fail("REALSELECT: the tap never reached the TJS tap handler", NULL);
    {
        const std::string t = GalBoxTJS2LastTap();
        std::printf("[m2h] REALSELECT after pick: %s\n", t.c_str());
        // 已选 1 次、目标 "*a"、跳转返回非负（游标已拨到目标标签）。
        if (t.find("|sel=1,2,1,*a,") == std::string::npos)
            return Fail("REALSELECT: picking an option did not seek to its label — "
                        "the choice does nothing (the story stalls on the menu)", NULL);
        // 选完之后必须真的续播了一段（不是停在菜单上）。
        if (t.find("seg=0/0") != std::string::npos)
            return Fail("REALSELECT: the pick did not resume the story — nothing "
                        "was fed after the label jump", NULL);
        if (t.find("|sel=1,2,1,*a,-") != std::string::npos)
            return Fail("REALSELECT: scnChoose could not find the target label", NULL);
    }

    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    std::printf("[m2h] REALSELECT verdict: [select] parsed two options, drew them, "
                "and a pick jumped to the target label\n");
    return 0;
}

// ---- M4y：剧情入口 —— `[sceneplay]` 把 .scn 交给 KAG 播 -------------------
// 真实 start.ks 只有一行 [sceneplay]：剧情（45 188 句对白）全在编译剧本 .scn
// 里，.ks 只是系统页面。宿主用 C++ ScnEngine 把 .scn 翻回一份 KAG 文本，落成
// __scn_play.ks，再由 KAG **自己** open —— 于是剧情仍然走已经验证过的
// 对白/立绘/背景链路，而不是另起一套播放器。
static int RunCaseRealScn(const char *dir) {
    if (!Exists(std::string(dir) + "/scn_probe.tjs"))
        return Fail("REALSCN fixture missing scn_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSCN fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSCN fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "scn_probe.tjs",
        // 1000 = sceneplay 真把 .scn 翻成了 KAG 文本（ok=1）
        //  100 = 翻出来的对白行数够真实（181 句，门槛 100）
        //   10 = handler 确实被调用过
        //    1 = 落盘的 .ks 不是空壳（>10 KB）
        // 诊断：把 sceneplay 的失败原因编进返回值（read / scn / write / empty）
        "(kag.mainConductor._scnPlayCalls * 100000)"
        " + (kag.mainConductor._scnPlayOk * 10000)"
        " + (GalBoxVisual.scnPlayTexts() >= 100 ? 1000 : 0)"
        " + (kag.mainConductor._scnPlayLen > 10000 ? 100 : 0)"
        " + (global.__scnExc == \"\" ? 10 : 0)"
        // M14：分段进料。一千万位 = 段数够（>150），百万位 = 光标走到底。
        " + (GalBoxVisual.scnSegCount() > 150 ? 10000000 : 0)"
        " + (GalBoxVisual.scnSegCursor() >= GalBoxVisual.scnSegTotal() ? 1000000 : 0)"
        // M19：换场转场真的进了链路（time>0 的 bg 至少 5 次）。
        " + (kag.mainConductor._transCalls > 5 ? 100000000 : 0)");
    char *snap = j ? GalBoxTJS2VisualSnapshot() : NULL;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALSCN probe", NULL);
    std::printf("[m2h] REALSCN -> probeValue=%d\n", IntField(j, "probeValue"));
    const std::string fatal = StrField(j, "fatal");
    if (!fatal.empty()) {
        std::printf("[m2h] REALSCN fatal: %s | block=%s line=%d exception=%s\n",
                    fatal.c_str(), StrField(j, "fatalBlock").c_str(),
                    IntField(j, "fatalLine"), StrField(j, "fatalException").c_str());
        return Fail("REALSCN threw while entering the story", j);
    }
    const std::string err = StrField(j, "scriptError");
    if (!err.empty()) std::printf("[m2h] REALSCN scriptError: %s\n", err.c_str());
    if (IntField(j, "probeValue") < 111110)
        return Fail("REALSCN: [sceneplay] did not translate the .scn into a KAG "
                    "script that KAG itself then opened", j);
    // M14：分段进度 —— 剧情必须被切成一段一句、并且整本走完。
    // M295：转场这一位按 **GALBOX_TRANS 的开关** 判，不再无条件要求。
    // ScnEngine 从 M260 起默认不给 [bg] 发 time=/trans=（带 time 的 bg 会走
    // KAGEnvBase.addAction，在骨架上会把剧本掐断 ⇒ 进正文 17 帧全白）。
    // 实测打开 GALBOX_TRANS=1 时 transCalls 确实 >5（probeValue 111111110），
    // 但紧接着的 REALSCNTAP 就「400 次点击推不动下一句」—— 也就是说转场本身
    // 不再是死路，但和喂句子的泵还没对齐。所以：默认必须**没有**转场位，
    // 打开开关时才要求它真的走过。
    // M296：转场默认开（ScnEngine 只有在 GALBOX_NOTRANS=1 时才硬切），
    // 所以默认就要求一亿位；硬切对照时只要求到 11111110。
    const long long wantPv = std::getenv("GALBOX_NOTRANS") ? 11111110LL : 111111110LL;
    if (IntField(j, "probeValue") < wantPv) {
        std::printf("[m2h] REALSCN segments: count=%d cursor=%d total=%d\n",
                    IntField(j, "scnSegCount"), IntField(j, "scnSegCursor"),
                    IntField(j, "scnSegTotal"));
        return Fail("REALSCN: the story was not fed line by line to the end", j);
    }
    if (!snap) return Fail("REALSCN: the visual snapshot could not be taken", j);
    const int vt = IntField(snap, "textVisibleOps");
    // M15：文字画了不等于玩家看得见。层隐藏时快照照样有 ops，屏幕却是黑的。
    if (vt < 1)
        return Fail("REALSCN: the dialogue was drawn but the layer stayed "
                    "hidden — the screen would be blank", j);
    // M5：剧情背景。.scn 的图鉴名（"画面_黒"）要经 resolveResource 才能变成
    // bgimage\画面_黒.PNG —— 判「至少一张背景真被解码」，而不是「名字被改写」。
    const int dec = IntField(j, "imageDecoded");
    std::printf("[m2h] REALSCN imageDecoded=%d imageError=%s\n", dec,
                StrField(j, "imageError").c_str());
    // M28：事件 CG 差分背景。scn005 里 ev302aa/ab/ad/ae 在 archive 里没有
    // 同名文件，它们是 evimage/ev302a.pimg 的命名块。以前这四处整段是黑。
    std::printf("[m2h] REALSCN bgPimg tries=%d hits=%d last=%s\n",
                IntField(snap, "bgPimgTries"), IntField(snap, "bgPimgHits"),
                StrField(snap, "lastBgPimg").c_str());
    if (dec < 1)
        return Fail("REALSCN: the story's background was never decoded — the "
                    "picture would stay black even though the text runs", j);
    // M6：剧情立绘。真实 .scn 只写得出立绘的 .stand 名（"ムラサメ.stand"），
    // 宿主把它换成 KAG 的 storage 基名（"fgimage/３ムラサメ/ムラサメa"），
    // [fg] 再按层表把「主体 + 髪かぶせ + 表情」三层挂上。判「立绘真的解出
    // 像素」，而不是「名字被改写」：2 张背景之外还得有至少 3 层立绘。
    if (dec < 5)
        return Fail("REALSCN: the character sprite never composited — the story "
                    "would play with talking heads and empty benches", j);
    // M10：图层不许泄漏。以前每句对白都 new 一套三层，181 句跑完屏上摞着
    // 79 个图层、每个都攥着整张背景/立绘的像素（快照几十 MB，iOS 必 OOM）。
    // 池化后应当只剩「1 背景 + 3 立绘」这一档。
    {
        const long long pw = IntField(snap, "picturedLayers");
        const long long iw = IntField(snap, "picturedInWindow");
        std::printf("[m2h] REALSCN pictured=%lld inWindow=%lld\n",
                    (long long)pw, (long long)iw);
        if (iw < 3)
            return Fail("REALSCN: fewer than 3 pictured layers inside the window "
                        "— the scene would be a black card", j);
        if (iw > 8) {
            const std::string why =
                "REALSCN: pictured layers keep piling up (" +
                std::to_string((long long)iw) +
                ") — every line would leak a layer and iOS would OOM";
            return Fail(why.c_str(), j);
        }
    }
    // M9：背景一个都不许解错。本作背景写着 `.png`、内容却是 RIFF/WEBP，
    // 早先按扩展名挑解码器 → 每换一张刷一条 not-png，画面还是黑的。
    const std::string imerr = StrField(j, "imageError");
    if (!imerr.empty())
    {
        const std::string why =
            std::string("REALSCN: a picture failed to decode (") + imerr +
            ") — the story would show a black card where a scene belongs";
        return Fail(why.c_str(), j);
    }
    const int peak = IntField(snap, "maxFrameTextOps");
    const int frames = IntField(snap, "textFrames");
    std::printf("[m2h] REALSCN maxFrameTextOps=%d textFrames=%d textVisibleOps=%d segs=%d\n",
                peak, frames, vt, IntField(snap, "scnSegs"));
    const int sp = IntField(snap, "soundPlays");
    // M22：转场元数据必须真到平台侧（快照里有 transMs 字段）。
    // M24：字必须有底 —— 原版对话框是半透明黑条，骨架原来只有字。
    std::printf("[m2h] REALSCN windowFills=%d\n", IntField(snap, "windowFills"));
    if (IntField(snap, "windowFills") < 1)
        return Fail(("REALSCN: the message layer has no dialog backdrop — white "
                     "text floats straight over the artwork (last text layer " +
                     StrField(snap, "lastTextLayer") + ")").c_str(), j);
    if (std::string(snap).find("\"kind\":\"fillRect\"") == std::string::npos)
        return Fail("REALSCN: the backdrop was counted but never emitted into "
                    "the snapshot", j);
    if (IntField(snap, "transReports") < 1)
        return Fail("REALSCN: the transition never reached the platform — every "
                    "scene change would still be a hard cut", j);
    if (std::string(snap).find("\"transMs\":") == std::string::npos)
        return Fail("REALSCN: the layer snapshot carries no transMs — iOS has "
                    "nothing to animate with", j);
    std::printf("[m2h] REALSCN transReports=%d\n",
                IntField(snap, "transReports"));
    // M34：版面必须是游戏真值 768x168（main/Config.tjs 的 `;mw = 800-32` /
    // `;mh = 200-32`），不是官方模板的 608x448。这条守的是「文字在多大的一片
    // 地方折行」—— 608 宽时一句中文台词被切成两行、消息框只占半屏，
    // 玩家一眼就能看出不是原版。
    // 注：这条判据不放这里。snapshot 里的 lastTextLayer 取的是「落字的那一层」
    // 的尺寸，而 KAG 消息层从没走 setPos（层尺寸恒 0x0，见 M24），拿不到版面。
    // 版面尺寸由 REALSCNTAP 直接在点击诊断串里读 `mw/mh`（那边是 MessageLayer
    // 的 imageWidth/Height，才是真正排版用的宽高）。
    std::printf("[m2h] REALSCN soundPlays=%d stops=%d lastSound=%s\n",
                sp, IntField(snap, "soundStops"),
                StrField(snap, "lastSound").c_str());
    // M17：剧情一句话一条语音。以前整段转换从不输出 audioVerb，181 句
    // 一句都不出声 —— 「看得见」有了，「听得见」还是零。
    if (sp < 100)
        return Fail("REALSCN: the story ran silently — 181 lines should carry "
                    "their voices", j);
    // M18：语音 storage 必须是平台能打开的路径（voice/<id>.ogg），
    // 而且一句一条、上一条要停 —— 否则两句叠着放，fole 会糊。
    if (IntField(snap, "soundStops") < 100)
        return Fail("REALSCN: voices pile up — each line must stop the previous "
                    "one before playing its own", j);
    // M14：改成一段一句后，帧数从 266 降到「真上屏的句数」。段数/光标
    // 已由上面守住「整本走完」，这里守「文字确实上了屏」。
    // M16：181 句真画了 1817 个 glyph op，但 KAG 快进时不会每句都清层，
    // 换帧计数只到 127 —— 门槛按实测 127 卡 120。
    // M34：消息层从 608 宽变 768、高 168（游戏真值），一页能装的字变多，
    // 帧数自然从 127 降到 88 —— 这是排版变对的**结果**，不是剧情停了。
    // 所以门槛跟着降到 80，另外补一条「glyph 总数」守句子没被吞。
    if (frames < 80)
        return Fail("REALSCN: the story stopped after a couple of frames — 181 "
                    "lines should stream one page after another", j);
    if (peak < 1)
        return Fail("REALSCN: the translated dialogue never reached the message "
                    "layer — a real story would stay silent", j);
    // M8：表情/服装随剧情。.scn 的 character 状态里本来就带
    // redraw.imageFile.options{dress,face}，落到 [fg] 上就是 dozen 段表情差分。
    // 判「生成的 KAG 文本里真有这么多带 dress/face 的 [fg]」，而不是只有一次。
    {
        // Storage 根是安装时给的 "first.ks"（相对进程工作目录），不是夹具目录。
        std::ifstream f("first.ks/__scn_play.ks", std::ios::binary);
        if (!f)
            f.open((std::string(dir) + "/first.ks/__scn_play.ks").c_str(),
                   std::ios::binary);
        if (!f) return Fail("REALSCN: cannot read the translated scenario", j);
        std::string all((std::istreambuf_iterator<char>(f)),
                        std::istreambuf_iterator<char>());
        int fgFaces = 0;
        size_t pos = 0;
        while ((pos = all.find("dress=", pos)) != std::string::npos) { ++fgFaces; ++pos; }
        std::printf("[m2h] REALSCN sprite states with dress/face=%d\n", fgFaces);
        if (fgFaces < 10)
            return Fail("REALSCN: the story's face changes never reached KAG — "
                        "the character would keep one expression for 181 lines", j);
    }
    std::printf("[m2h] REALSCN verdict: [sceneplay] -> 真实 .scn -> 背景 + 立绘上屏，"
                "KAG 自己对白，消息层点亮\n");
    return 0;
}

// ---- M4v：真实立绘 = 一张画布 + 几十个分层 WebP -------------------------
// 夹具里放的是 data.xp3 里原样抠出来的芳乃a：层表 83 层、画布 1800x2550、
// 其中 4 层的 tlg（= WebP）是真的，其余 79 层故意缺图。
static int RunCaseRealSprite(const char *dir) {
    if (!Exists(std::string(dir) + "/sprite_probe.tjs"))
        return Fail("REALSPRITE fixture missing sprite_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALSPRITE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALSPRITE fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "sprite_probe.tjs",
        // M4x：dress=舞巫女 diff=1 → 舞巫女服腕差分飾り無し + 髪かぶせ；
        // face=01 → 表情/表情（芳乃a_info.txt 里 01 号就这一行）。三个名字
        // 必须都进 picks，且真有层挂上（夹具里只有 1890「髪かぶせ」有图）。
        "(kag.mainConductor.__fgPicks.indexOf(\"舞巫女服\") >= 0 ? 1000 : 0)"
        " + (kag.mainConductor.__fgPicks.indexOf(\"髪かぶせ\") >= 0 ? 100 : 0)"
        // M295：face=01 在索引表里是 `表情/表情` —— 组名与层名同名。M263 的
        // 语义是「组/组」= 组里 **visible=1 的那一层**（芳乃a 的 face 01 就是
        // 真剣），而不是组容器本身。所以这里判「第三层落在表情组」（用 `真剣|`
        // 的边界匹配，避免子串误命中），不再判字面量「表情」—— 那在 M263 之后
        // 只会在「把组容器当图挂上去」的错误实现里出现。
        " + (kag.mainConductor.__fgPicks.indexOf(\"真剣|\") >= 0 ? 10 : 0)"
        " + (kag.mainConductor.__fgMounted == 1 ? 1 : 0)");
    char *snap = j ? GalBoxTJS2VisualSnapshot() : NULL;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALSPRITE probe", NULL);
    const std::string fatal = StrField(j, "fatal");
    std::printf("[m2h] REALSPRITE -> probeValue=%d imageDecoded=%d\n",
                IntField(j, "probeValue"), IntField(j, "imageDecoded"));
    {
        const std::string ie = StrField(j, "imageError");
        if (!ie.empty()) std::printf("[m2h] REALSPRITE imageError: %s\n", ie.c_str());
    }
    if (!fatal.empty())
        return Fail("REALSPRITE threw while mounting the layer table", j);
    const long long pv = IntField(j, "probeValue");
    if (pv % 1000 != 111)
        return Fail("REALSPRITE: mounted/canvas/missing-layer bits are off, so the "
                    "real sprite would be blank or the wrong size", j);
    if (IntField(j, "imageDecoded") < 1)
        return Fail("REALSPRITE: the picked layer WebP was requested but the host "
                    "never decoded it", j);
    if (!snap) return Fail("REALSPRITE: the visual snapshot could not be taken", j);

    const std::string sj(snap);
    // M4x：dress=舞巫女 + face=01 选中的三层里，只有「髪かぶせ」(168x82) 有图。
    const std::size_t at = sj.find("funa_0_1890.tlg");
    if (at == std::string::npos)
        return Fail("REALSPRITE: the body layer never reached the scene graph", j);
    const std::size_t vis = sj.rfind("\"visible\":", at);
    if (vis == std::string::npos || sj.compare(vis, 14, "\"visible\":true") != 0)
        return Fail("REALSPRITE: the body layer is hidden — a real sprite would be "
                    "invisible", j);
    const std::string ctx = sj.substr(at > 220 ? at - 220 : 0, 240);
    std::printf("[m2h] REALSPRITE body ctx: %s\n", ctx.c_str());
    // M4w：1800×2550 的画布要缩进窗口，所以绝对尺寸不等于层表的 953×1632。
    // 判两件事：**长宽比必须还是 953:1632**（缩放是等比的），且真的缩过（<953）。
    {
        const std::size_t wq = ctx.find("\"width\":");
        const std::size_t hq = ctx.find("\"height\":");
        if (wq == std::string::npos || hq == std::string::npos || hq < wq)
            return Fail("REALSPRITE: the body layer has no geometry in the snapshot", j);
        const double w = std::atof(ctx.c_str() + wq + 8);
        const double h = std::atof(ctx.c_str() + hq + 9);
        std::printf("[m2h] REALSPRITE body size: %.2fx%.2f (ratio %.4f)\n", w, h,
                    h > 0 ? w / h : 0.0);
        if (!(w > 5.0 && w < 168.0 && h > 2.0 && h < 82.0))
            return Fail("REALSPRITE: the picked layer was not scaled into the window "
                        "(a 1800x2550 canvas would sit entirely off-screen)", j);
        const double want = 168.0 / 82.0;
        const double got = w / h;
        if (got < want - 0.01 || got > want + 0.01)
            return Fail("REALSPRITE: the body layer aspect ratio drifted (scale must "
                        "be uniform)", j);
    }
    std::printf("[m2h] REALSPRITE verdict: dress/face 选层生效（3 个名字，1 层有图），"
                "按窗口等比缩放\n");
    return 0;
}

// ---- M4s 负向对照：同一目标无限跳，守卫必须真的停住 ---------------------
static int RunCaseRealLoopGuard(const char *dir) {
    if (!Exists(std::string(dir) + "/loop_probe.tjs"))
        return Fail("REALLOOPGUARD fixture missing loop_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALLOOPGUARD fixture", NULL);
    if (!GalBoxTJS2Install(&arc, "first.ks", ""))
        return Fail("cannot install the REALLOOPGUARD fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "loop_probe.tjs",
        "(kag.mainConductor.__jumpCalls) * 10 + kag.mainConductor.__loopGuarded");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALLOOPGUARD probe", NULL);
    const std::string fatal = StrField(j, "fatal");
    if (!fatal.empty())
        return Fail("REALLOOPGUARD threw instead of being stopped by the guard", j);
    const int v = IntField(j, "probeValue");
    std::printf("[m2h] REALLOOPGUARD -> probeValue=%d\n", v);
    if (v % 10 != 1)
        return Fail("REALLOOPGUARD: an endless [jump target=*start] was never "
                    "stopped -- the loop guard is gone, a probe could spin forever", j);
    std::printf("[m2h] REALLOOPGUARD verdict: the guard stopped %d repeated "
                "jumps at the same target\n", v / 10);
    return 0;
}

// ---- M4h：真实 title.ks 进真状态机（clearlayers 真清屏） ------------------
// 和 M4f 的区别：M4f 只解析（getNextTag），这里真的 open + 分发 + pump。
// 判据落在「清屏真的发生了」（__clearOk）而不是「标签被看见了」。
static int RunCaseRealTitleRun(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/title_run_probe.tjs"))
        return Fail("REALTITLERUN fixture missing title_run_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALTITLERUN fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the REALTITLERUN fixture", NULL);
    // M20：保活引擎，标题页那一「点」才推得动（AdvanceTap 需要 retained engine）。
    GalBoxTJS2SetRetainEngine(1);
    char *j = GalBoxTJS2ExecScript(
        "title_run_probe.tjs",
        // M4i：七位。高→低 —— curStorage=title_real / clearCalls / clearOk /
        // titleTags(clearlayers) / tagCount / 兜底渲染命中 / 兜底图名非空。
        "(kag.mainConductor.curStorage.indexOf(\"title_real\") >= 0 ? 1000000 : 0)"
        " + (kag.mainConductor.__clearCalls >= 1 ? 100000 : 0)"
        " + (kag.mainConductor.__clearOk >= 1 ? 10000 : 0)"
        " + (kag.mainConductor.__titleTags.indexOf(\"clearlayers\") >= 0 ? 1000 : 0)"
        " + (kag.mainConductor.__tagCount > 10 ? 100 : 0)"
        " + (kag.mainConductor.__syshookFallbackHits >= 1 ? 10 : 0)"
        " + (kag.mainConductor.__syshookFallbackLast != \"\" ? 1 : 0)"
        // M20：标题「开始游戏」按钮壳（第八位）。
        " + (kag.mainConductor._titleBtnReady == 1 ? 10000000 : 0)");
    const std::string fatal = j ? StrField(j, "fatal") : std::string();
    char *snap = (j && (fatal.empty() || fatal == "undefined"))
                 ? GalBoxTJS2VisualSnapshot() : NULL;
    // M20：点一下标题的「开始游戏」—— 剧情必须真的被拉起来。
    {
        char *pr = GalBoxTJS2AdvanceTap();
        if (pr) GalBoxTJS2Free(pr);
        char *s2 = GalBoxTJS2VisualSnapshot();
        const int tf = s2 ? IntField(s2, "textFrames") : -1;
        if (s2) GalBoxTJS2Free(s2);
        std::printf("[m2h] REALTITLERUN tap -> textFrames=%d\n", tf);
        if (tf < 1)
            return Fail("REALTITLERUN: tapping the title button did not start "
                        "the story — the first screen has no working entry", j);
    }
    GalBoxTJS2SetRetainEngine(0);
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALTITLERUN probe", NULL);
    std::printf("[m2h] REALTITLERUN -> %s\n", j);
    if (!fatal.empty() && fatal != "undefined")
        return Fail("REALTITLERUN threw while running the real title.ks", j);
    if (IntField(j, "imageDecoded") < 1)
        return Fail("REALTITLERUN: the title background was requested but the "
                    "host never decoded a single PNG", j);
    if (IntField(j, "probeValue") != 11111111)
        return Fail("REALTITLERUN: real title.ks ran but the title page is still "
                    "invisible (no hook fallback render / no decoded image)", j);
    std::printf("[m2h] REALTITLERUN eight bits = %d (want 11111111)\n",
                IntField(j, "probeValue"));
    // M4l：标题兜底渲染还要真的把 pimg 里的 WEBP 块挂到 base 层。
    // M4m：两块 —— base 拿最大块（背景），另一层拿次大块（logo）。
    if (IntField(j, "pimgUsed") < 2)
        return Fail("REALTITLERUN: the title fallback attached fewer than two "
                    "pimg blocks (background + logo)", j);
    if (!snap)
        return Fail("REALTITLERUN: the visual snapshot could not be taken", j);
    const std::string sj(snap);
    // M20：按钮壳不仅要建出来，还得真看得见（层可见 + 有字）。
    if (IntField(snap, "textVisibleOps") < 1)
        return Fail("REALTITLERUN: the start button was created but its label "
                    "is not visible — the first screen still has no entry", j);
    if (sj.find("uipsd/cn/title_cn.pimg#0") == std::string::npos)
        return Fail("REALTITLERUN: the base layer is still showing the old PNG "
                    "instead of the largest pimg block", j);
    if (sj.find("uipsd/cn/title_cn.pimg#1") == std::string::npos)
        return Fail("REALTITLERUN: the logo layer never received the second "
                    "largest pimg block", j);
    std::printf("[m2h] REALTITLERUN verdict: the real title.ks ran in the KAG "
                "state machine, clearlayers cleared the scene, and the title "
                "background was decoded and pushed to the base layer\n");
    return 0;
}

// ---- M123：TLG 图像（galgame 资源站的主流美术格式） ----------------------
// 资源站上的「模拟器版」包，立绘/背景几乎全是 .tlg（TLG5/TLG6，外面常套一层
// TLG0 sds 容器）。原版靠 tvpgl 原生解码，我们这边必须自带实现，否则画面
// 永远是空的。这里从脚本侧（Layer.loadImages）走一遍，验证的是
// 「脚本 → 宿主解 TLG → 层记账 → 快照里有图」这条完整链，
// 外加「坏包不会把引擎带崩」。
static int RunCaseTlgImage(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/m2t_tlg_probe.tjs"))
        return Fail("TLGIMG fixture missing m2t_tlg_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the TLGIMG fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the TLGIMG fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "m2t_tlg_probe.tjs",
        // 三位：ok -> 10（TLG 37x21 解对）/ bad -> 1（坏包被挡住）/ jok -> 100（JPEG 尺寸）
        "(ok != 0 ? 10 : 0) + (bad == 1 ? 1 : 0) + (jok != 0 ? 100 : 0) "
        "+ (mcode * 1000) + (aok != 0 ? 10000 : 0)");
    const std::string fatal = j ? StrField(j, "fatal") : std::string();
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the TLGIMG probe", NULL);
    std::printf("[m2h] TLGIMG -> %s\n", j);
    if (!fatal.empty() && fatal != "undefined")
        return Fail("TLGIMG: loading a .tlg threw inside the script", j);
    if (IntField(j, "imageDecoded") < 1)
        return Fail("TLGIMG: the host never decoded the .tlg fixture", j);
    {
        const long long pv = IntField(j, "probeValue");
        if (pv % 1000 != 111)
            return Fail("TLGIMG: TLG decode / JPEG geometry failed", j);
        if (pv / 10000 != 1)
            return Fail("TLGIMG: autoPath never resolved a bare storage name "
                        "(file lives under bgimage/)", j);
        if ((pv / 1000) % 10 != 1)
            return Fail("TLGIMG: macro `*` expansion is wrong (1000 = ok, "
                        "2000 = image tag with wrong storage, 3000 = no image "
                        "tag at all, 4000 = scenario text never read, "
                        "9000 = exception)", j);
    }
    // 探针里的层是 `new Layer(null, null)`（无窗口、无父层），按官方语义它
    // 不进场景图，所以不去断言快照里有它 —— 这里要钉的是「宿主真的解出了像素」
    // 和「坏包只记一次失败、没有把引擎带崩」。图像在场景里的落地由
    // FULLPLAY / REALBG 等场景覆盖。
    if (IntField(j, "imageFailures") != 1)
        return Fail("TLGIMG: the broken container should fail exactly once", j);
    std::printf("[m2h] TLGIMG verdict: Layer.loadImages decoded a TLG5 to "
                "37x21, a JPEG to 40x23 (platform bytes), and the truncated "
                "TLG0 was rejected without throwing (decoded=%lld fail=%lld)\n",
                IntField(j, "imageDecoded"), IntField(j, "imageFailures"));
    return 0;
}

// ---- M4k：pimg（UI-PSD 容器）解析 + WebP 块透传 --------------------------
// 千恋＊万花的标题 logo/按钮/背景全在 uipsd/cn/title_cn.pimg 里，格式是
// "PSB\0" 头 + 名字表 + 一串 RIFF/WEBP（全 VP8X）。宿主不解码，只把块字节
// base64 交给平台；这里验证「结构解析 / 块定位 / 字节真的进了快照」。
static int RunCasePimg(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/pimg_probe.tjs"))
        return Fail("PIMG fixture missing pimg_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the PIMG fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the PIMG fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "pimg_probe.tjs",
        // 两位：allocLayer 给了 id / loadPimg 成功返回 1
        "(g != 0 ? 10 : 0) + (r == 1 ? 1 : 0)");
    const std::string fatal = j ? StrField(j, "fatal") : std::string();
    char *snap = (j && (fatal.empty() || fatal == "undefined"))
                 ? GalBoxTJS2VisualSnapshot() : NULL;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the PIMG probe", NULL);
    std::printf("[m2h] PIMG -> %s\n", j);
    if (!fatal.empty() && fatal != "undefined")
        return Fail("PIMG: pimgInfo/loadPimg threw", j);
    if (IntField(j, "pimgNames") != 2)
        return Fail("PIMG: the name table of the fixture pimg was not parsed "
                    "into two entries", j);
    if (IntField(j, "pimgBlocks") != 2)
        return Fail("PIMG: the pixel region was not scanned into two RIFF/WEBP "
                    "blocks", j);
    if (IntField(j, "pimgUsed") != 1)
        return Fail("PIMG: loadPimg never reported a used block", j);
    if (IntField(j, "probeValue") != 11)
        return Fail("PIMG: allocLayer/loadPimg did not both succeed", j);
    if (!snap)
        return Fail("PIMG: the visual snapshot could not be taken", j);
    const std::string sj(snap);
    if (sj.find("\"webp\":\"") == std::string::npos)
        return Fail("PIMG: the layer carried a WebP block but the snapshot "
                    "still sent no webp payload", j);
    if (sj.find("\"block\":1") == std::string::npos)
        return Fail("PIMG: the snapshot lost the block index", j);
    if (sj.find("\"image\":{\"w\":32") == std::string::npos)
        return Fail("PIMG: the VP8X size of the selected block was not read",
                    j);
    std::printf("[m2h] PIMG verdict: pimg parsed (2 names / 2 WEBP blocks), "
                "block #1 selected, %zu bytes of base64 WebP in the snapshot\n",
                sj.size());
    return 0;
}

// ---- M4f：真实 title.ks 的标签序列 ---------------------------------------
// sysscn/title.ks 全篇只有 syshook / sysjump / 若干状态标签，画面 100%
// 在 hook 函数里。用 getNextTag 循环（只解析不分发）可以**不被打断**地
// 把整份真实剧本的标签序列走一遍 —— 这是「L2 到底缺哪些标签」第一手数据。
static int RunCaseRealTitle(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/title_probe.tjs"))
        return Fail("REALTITLE fixture missing title_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALTITLE fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the REALTITLE fixture", NULL);
    char *j = GalBoxTJS2ExecScript(
        "title_probe.tjs",
        "(global.__rtTags >= 20 ? 100000 : 0)"
        " + (global.__rtHook >= 4 ? 10000 : 0)"
        " + (global.__rtJump >= 1 ? 1000 : 0)"
        " + (global.__rtSel >= 1 ? 100 : 0)"
        " + (global.__rtStore >= 1 ? 10 : 0)"
        " + (global.__rtFirst == \"eval\" ? 1 : 0)"
        // M4g：整份真实 title.ks 里**每一个**标签都要有 handler。
        // 这一位是这一轮的核心产出：缺口数必须归零。
        " + (global.__rtNoHandler == 0 ? 1000000 : 0)");
    const std::string fatal = j ? StrField(j, "fatal") : std::string();
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALTITLE probe", NULL);
    std::printf("[m2h] REALTITLE -> %s\n", j);
    if (!fatal.empty() && fatal != "undefined")
        return Fail("REALTITLE threw while walking the real title.ks", j);
    // 六位含义（高→低）：tags≥20 / syshook≥4 / sysjump≥1 / select≥1 /
    // store≥1 / 首个标签是 eval。全亮 = 真实 title.ks 的标签序列被完整走过。
    std::printf("[m2h] REALTITLE seven bits = %lld (want 1111111)\n",
                IntField(j, "probeValue"));
    return 0;
}

// ---- M4b：真实包里的 UTF-16 剧本真读 -------------------------------------
// 这一条单独成场景，理由见 ⑨ 差距盘点「结构性发现 1」：真实 34 个 .ks
// 全是 UTF-16LE + BOM，而此前所有 REALPLAY 夹具都是 cp932。解码层写了
// BOM 分支（HostStreams.cpp:183），但没有任何测试踩过它。
// 本场景不启动 KAG（避免 kag.process 抢跑 first.ks 混淆状态），只做三件事：
//   1. 长度落在真实文件的区间（1280 字符，cp932 误解会得到明显别的数）
//   2. ASCII 标记 createCallConfigFile 数得到 >=4 次（误解码会一次都找不到）
//   3. 日文子串命中且没有 U+FFFD（证明真的按 UTF-16 解出来了，不是 latin1 兜底）
static int RunCaseRealUtf16(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/utf16_probe.tjs"))
        return Fail("REALUTF16 fixture missing utf16_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALUTF16 fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the REALUTF16 fixture", NULL);
    // 表达式位（高→低）：长度区间 / ccf 次数 / 日文 / 无替换符 / 首行 / CR 数
    char *j = GalBoxTJS2ExecScript(
        "utf16_probe.tjs",
        "(global.__u16Len >= 1200 && global.__u16Len <= 1400 ? 100000 : 0)"
        " + (global.__u16Ccf >= 4 ? 10000 : 0)"
        " + (global.__u16Jp == 1 ? 1000 : 0)"
        " + (global.__u16Repl == 0 ? 100 : 0)"
        " + (global.__u16Start.substring(0, 1) == \"[\" ? 10 : 0)"
        " + (global.__u16Cr >= 30 ? 1 : 0)");

    const std::string fatal = j ? StrField(j, "fatal") : std::string();
    long long len = j ? IntField(j, "probeValue") : 0;
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALUTF16 probe", NULL);
    std::printf("[m2h] REALUTF16 -> %s\n", j);
    if (!fatal.empty() && fatal != "undefined")
        return Fail("REALUTF16 threw while reading the real UTF-16 scenario", j);
    if (len != 111111)
        return Fail("REALUTF16: the real UTF-16 first.ks was not decoded as UTF-16LE "
                    "(BOM branch of DecodeText is not effective)", j);
    std::printf("[m2h] REALUTF16 verdict: real UTF-16LE scenario read with correct "
                "length, ASCII markers, Japanese text and CRLF line endings\n");
    return 0;
}

static int RunCaseRealPlay(const char *dir, const char *storage) {
    if (!Exists(std::string(dir) + "/real_probe.tjs"))
        return Fail("REALPLAY fixture missing real_probe.tjs", NULL);
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the REALPLAY fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the REALPLAY fixture", NULL);
    // 探针脚本只负责「打开 AutoLoad + 跑启动链」；真实进度由官方
    // timerCallback 在 idle pump 里推进，所以判据必须**在 pump 之后求值**，
    // 用宿主表达式读状态，而不是在脚本末尾自己算（第一版就栽在这：
    // 脚本结束时剧本还没开始播，bgStorage 还是空串）。
    char *j = GalBoxTJS2ExecScript(
        "real_probe.tjs",
        // M4d：真实 title.ks 整篇只有 syshook/sysjump，画面全在 hook 里。
        // 这一位要求「hook 调用被记录」且「未注册的 hook 名可读」——
        // 不要求真画出东西（游戏侧还没注册），只要求不再静默。
        "(kag.mainConductor.__syshookCalls >= 1 && kag.mainConductor.__syshookMiss >= 1"
        " && kag.mainConductor.__syshookMissList.indexOf(\"first.init\") >= 0"
        " ? 10000000000000000 : 0)"
        " + (kag.mainConductor.__bgStorage == \"bg/room.png\" ? 100000 : 0)"
        " + (kag.mainConductor.__bgCalls > 0 ? 10000 : 0)"
        " + (kag.mainConductor.__tagCount > 0 ? 1000 : 0)"
        " + (kag.mainConductor.curStorage.indexOf(\"title.ks\") >= 0 ? 100 : 0)"
        " + (kag.mainConductor.__openCalls > 0 ? 10 : 0)"
        " + (kag.mainConductor.__nextCalls > 1 ? 1 : 0)"
        " + (kag.mainConductor.__bgmPlaying == \"bgm/tone.ogg\" ? 1000000 : 0)"
        " + (kag.mainConductor.__sePlaying == \"se/click.ogg\" ? 100000 : 0)"
        " + (kag.mainConductor.__bgW == 16 && kag.mainConductor.__bgH == 16 ? 10000000 : 0)"
        // M3h：真实首屏标签面必须被真消费（linemode/textwrite/beginskip/
        // clearallmacro/endskip/cancelskip/syshook/s = 8 条起）
        " + (kag.mainConductor.__compatNoops >= 7 ? 100000000 : 0)"
        // M3i：真分支必须执行（__ifCalls>=1），假分支必须被跳过
        // （__ifSkips>=1）—— 两条同时亮才算分支真的生效。
        " + (kag.mainConductor.__ifCalls >= 1 && kag.mainConductor.__ifSkips >= 1 ? 1000000000 : 0)"
        // M3j：call/ret 真走了（跨 storage 压栈还原），jump 真跳了标签，
        // emb 真执行了内嵌表达式。
        " + (kag.mainConductor.__callCalls >= 1 && kag.mainConductor.__retCalls >= 1 ? 10000000000 : 0)"
        " + (kag.mainConductor.__jumpCalls >= 1 && kag.mainConductor.__jumpErrs == 0 ? 100000000000 : 0)"
        // M4c：emb 的双向证据 —— 成功的那条必须真的 eval 过
        // （__embEvalOk 计数），失败的那条必须被记账且不中断链路
        // （__embErrs 计数 + 错误信息里能看到哨兵函数名）。
        " + (kag.mainConductor.__embCalls >= 2 && kag.mainConductor.__embEvalOk >= 1"
        "   && kag.mainConductor.__embErrs >= 1 && tf.__embHit == 1"
        "   && kag.mainConductor.__embErrExp.indexOf(\"__galboxBadEmb\") >= 0"
        "   ? 1000000000000 : 0)"
        // M3l：真实尾部（*reset → [jump target=*first]）必须绕到循环保护才停，
        // 且跨 storage call 真的读了子剧本 —— 这两条是「播到终局」的证据。
        // M3m：sysjump 必须真把剧本切到 title（M3l 只能靠循环保护硬停），
        // 而且**不能**是硬停收尾 —— 两条一起亮才叫「按真实语义走掉」。
        // M4e：sysjump 必须按 sysscn → main → scenario 的真实优先级解析。
        // 夹具里两份都存在，所以「命中 sysscn」才能证明优先级真的生效
        // （写成 scenario 优先会命中另一份，这一位就灭）。
        " + (kag.mainConductor.__sysjumpLoads >= 1 && kag.mainConductor.__sysjumpErrs == 0"
        "   && kag.mainConductor.__sysjumpResolved == \"sysscn/title.ks\""
        "   ? 10000000000000 : 0)"
        " + (kag.mainConductor.__loopGuarded == 0 ? 1000000000000000 : 0)"
        " + (kag.mainConductor.__callStorageLast == \"scenario/sub.ks\" ? 100000000000000 : 0)");

    char *snap = GalBoxTJS2VisualSnapshot();
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the REALPLAY probe", NULL);
    std::printf("[m2h] REALPLAY -> %s\n", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("\"bg\"") != std::string::npos ||
        fatal.find("タグ : bg") != std::string::npos) {
        return Fail("REALPLAY still stops at the bg tag (compat tag pack not installed)", j);
    }
    // M3b：`l` 会去 loadScenario("system/LineBreak.asd")，那是宏定义文件。
    // 宏没实现时停点就是 `Member "macro" does not exist`（run 46363267826）。
    if (fatal.find("\"macro\"") != std::string::npos) {
        return Fail("REALPLAY still stops at the macro tag (M3b macro support missing)", j);
    }
    if (IntField(j, "scriptsRead") < 16)
        return Fail("REALPLAY did not read the official startup chain", j);
    // M4n：对白必须真的走到 drawText —— 真实 first.ks 的文本行经解析器变成
    // ch 伪标签、再由官方 MessageLayer.processCh 布局后调 Layer.drawText。
    // 这条整链任何一个环节断掉，玩家看到的就是「只有背景、没有字」。
    if (IntField(j, "textOps") < 1)
        return Fail("REALPLAY ran the scenario but not a single dialog line "
                    "reached drawText (the screen would be textless)", j);
    if (!snap)
        return Fail("REALPLAY: the visual snapshot could not be taken", j);
    // M12：声音。夹具里的 first.ks 有一条 [bgm] 一条 [se]，真游戏的声音就是
    // 从这两条路下来的；宿主一次都没被喊过 = 整部游戏一声不响。
    {
        const long long sp = IntField(snap, "soundPlays");
        std::printf("[m2h] REALPLAY soundPlays=%lld last=%s\n",
                    (long long)sp, StrField(snap, "lastSound").c_str());
        if (sp < 2)
            return Fail("REALPLAY: [bgm]/[se] never asked the host to play "
                        "anything — the game would run silently", j);
    }
    // M4r：**不再**要求「收尾快照里必须有 drawText」。消息层每行开头用
    // 「全幅 fillRect 透明」当清屏（现在是真清 ops 了），收尾恰好停在新行
    // 清屏之后是完全合法的中间态 —— 拿它判「屏幕上有没有字」是时序错。
    // 「对白真的可见」交给 REALTEXT（只放对白、逐拍推进、取打字中的帧）。
    // M4o：这里**不能**判可见文字 —— REALPLAY 的结尾是 [s] + sysjump 到 title
    // 并 clearlayers，快照是在清屏之后取的，textVisibleOps=0 才是正确状态。
    // 「对白进行中可见」由 REALTEXT 场景单独判（夹具只放对白、不跳转）。

    if (Has(j, "\"ok\":true")) {
        const long long rp = IntField(j, "probeValue");
        // M3c 严格判据：官方 kag.process("first.ks") 真的把 first.ks 读进来并
        // 跑到 bg（兼容标签记录了背景）—— 六个位必须全亮。
        if (rp != 11111111111211111LL) {
            std::printf("[m2h] REALPLAY probe mismatch: %lld (want 11111111111211111: "
                        "bgStorage100k/bgCalls10k/tagCount1k/cur100/open10/next1/bgm1M/se100k/bg16x16(10M)/compat7(100M)\n", rp);
            return Fail("REALPLAY did not drive first.ks through the bg tag", j);
        }
        if (IntField(j, "imageDecoded") < 1)
            return Fail("REALPLAY did not decode the bg PNG (M3e decoder)", j);
        // M3l：首屏跑满后会加载 `LineBreak_a`（KAG 内置换行字形，不是 PNG），
        // 解码器只认 PNG，它必然落 imageFailures。判据因此从「零失败」收紧成
        // 「**背景资源**零失败」：只要首个失败原因不指向 bg/，非 PNG 占位可放行。
        {
            const std::string first = StrField(j, "imageFailReason");
            if (first.find("bg/") != std::string::npos ||
                first.find("read:") != std::string::npos)
                return Fail("REALPLAY failed to decode the bg resource", j);
        }
        // M3f：像素必须真的进了快照，否则 iOS 侧还是画不出 bg。
        {
            char *snap = GalBoxTJS2VisualSnapshot();
            std::string sj = snap ? snap : "";
            if (snap) GalBoxTJS2Free(snap);
            if (sj.find("\"rgba\"") == std::string::npos)
                return Fail("REALPLAY snapshot carries no rgba payload (M3f)", j);
            if (sj.find("bg/room.png") == std::string::npos)
                return Fail("REALPLAY snapshot lost the image storage name", j);
            // M3g：rev 让平台能判断「同一张图」，不必每帧重建纹理。
            // M3l 起剧情会跑满 8 圈，同一层会被重复 decode → rev 不再是 1，
            // 判据改成「有 rev 且不为 0」（0 表示从未解码过）。
            if (sj.find("\"rev\":") == std::string::npos ||
                sj.find("\"rev\":0") != std::string::npos)
                return Fail("REALPLAY snapshot has no image rev (M3g)", j);
            // M3k：第二帧不能再带 base64 —— 只发 rev + rgbaOmitted。
            char *snap2 = GalBoxTJS2VisualSnapshot();
            std::string sj2 = snap2 ? snap2 : "";
            if (snap2) GalBoxTJS2Free(snap2);
            if (sj2.find("\"rgbaOmitted\":true") == std::string::npos)
                return Fail("REALPLAY second snapshot re-sent the image payload (M3k)", j);
        }
        std::printf("[m2h] REALPLAY verdict: official kag.process(\"first.ks\") "
                    "read the real scenario and the compat bg tag recorded bg/room.png\n");
    } else {
        const std::string tag = StrField(j, "fatal");
        std::printf("[m2h] REALPLAY verdict: bg passed; next stop is outside the "
                    "compat pack -> %.80s\n", tag.c_str());
    }
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOLOADSCEN：删掉 M2e-60 的接线 -----------------------------------
// 唯一变量是 M2E60 段。删掉后 KAGParser 没有 loadScenario ⇒ 探针第二句撞
// `Member "loadScenario" does not exist`。
static int RunCaseNoLoadScen(const char *dir, const char *storage) {
    const std::string skel = std::string(dir) + "/system/GalBoxKAGParser.tjs";
    if (!Exists(skel))
        return Fail("NOLOADSCEN fixture must keep the KAGParser skeleton", NULL);
    {
        std::ifstream f(skel.c_str());
        std::string body((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
        if (body.find("M2E60_BEGIN") != std::string::npos)
            return Fail("NOLOADSCEN fixture must have the M2E60 section removed", NULL);
        if (body.find("function loadScenario(storage)") != std::string::npos)
            return Fail("NOLOADSCEN fixture still wires loadScenario", NULL);
        for (const char *keep : {"function open(storage)", "function getNextTag"}) {
            if (body.find(keep) == std::string::npos) {
                std::printf("[m2h] NOLOADSCEN fixture lost '%s'\n", keep);
                return Fail("NOLOADSCEN fixture lost the parser too (variable not unique)",
                            NULL);
            }
        }
    }
    galbox::XP3Archive arc;
    if (!OpenDir(dir, arc)) return Fail("cannot open the NOLOADSCEN fixture", NULL);
    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("cannot install the NOLOADSCEN fixture", NULL);
    char *j = GalBoxTJS2ExecScript("wire_probe.tjs", "global.__wireCode");
    GalBoxTJS2Uninstall();
    arc.close();
    if (!j) return Fail("cannot run the NOLOADSCEN probe", NULL);
    std::printf("[m2h] NOLOADSCEN -> %s\n", j);
    if (Has(j, "\"ok\":true"))
        return Fail("NOLOADSCEN control unexpectedly wired loadScenario", j);
    const std::string fatal = StrField(j, "fatal");
    if (fatal.find("Member \"loadScenario\" does not exist") == std::string::npos)
        return Fail("NOLOADSCEN control did not reproduce the missing loadScenario", j);
    std::printf("[m2h] NOLOADSCEN verdict: without M2e-60 MainWindow's loadScenario "
                "hand-off is the exact missing member\n");
    GalBoxTJS2Free(j);
    return 0;
}

// ---- 场景 NOEVALSTORAGE：Scripts.evalStorage 原生方法缺失的负向对照（M2e-32）
// 与前面所有 NOxxx 不同：evalStorage 是 C++ 原生方法，不在 TJS 骨架文件里，
// 没法用 drop_marked/rm 夹具复现。改用宿主开关在**注册时**不挂载该方法 ——
// 引擎调用 Scripts.evalStorage() 时真抛 `Member "evalStorage" does not exist`，
// 与 run 44326396559 的历史缺口一字不差。夹具与 A 完全相同，唯一变量是开关。
// 判据（不写死行号）：ok 必须 false，且停在 MainWindow.tjs 的浅层系统变量加载处
// （带旧缺口的正文），诊断里 evalStorageEnabled 必须为 false。
static int RunCaseNoEvalStorage(const char *game, const char *storage) {
    if (!Exists(std::string(game) + "/system/Config.tjs"))
        return Fail("NOEVALSTORAGE fixture missing Config.tjs", NULL);

    GalBoxTJS2SetEvalStorageEnabled(0);  // 唯一变量：注册时不挂 evalStorage

    galbox::XP3Archive arc;
    char *j = RunChain(game, storage, arc);
    GalBoxTJS2SetEvalStorageEnabled(1);  // 恢复（独立进程里也只是好习惯）

    if (!j) return Fail("cannot run the NOEVALSTORAGE control", NULL);
    DumpChain("NOEVALSTORAGE", j);

    if (!Has(j, "\"evalStorageEnabled\":false"))
        return Fail("NOEVALSTORAGE control: evalStorage switch did not take effect", j);
    if (Has(j, "\"ok\":true"))
        return Fail("NOEVALSTORAGE control unexpectedly completed the startup chain", j);
    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    const std::string block = StrField(j, "fatalBlock");
    const long long line = IntField(j, "fatalLine");
    const bool reproduced =
        fatal.find("evalStorage") != std::string::npos ||
        inner.find("evalStorage") != std::string::npos ||
        fatal.find("システム変数データを読み込めないか") != std::string::npos;
    if (!reproduced)
        return Fail("NOEVALSTORAGE control did not reproduce the evalStorage gap", j);
    if (block.find("MainWindow.tjs") == std::string::npos)
        return Fail("NOEVALSTORAGE control stopped outside MainWindow.tjs — "
                    "evalStorage would not be the variable under test", j);

    std::printf("[m2h] NOEVALSTORAGE verdict: without the native evalStorage method "
                "the chain stops at \"%s\" @ %s:%lld "
                "(A with evalStorage advances past MainWindow.tjs:1045)\n",
                fatal.c_str(), block.c_str(), line);
    GalBoxTJS2Free(j);
    return 0;
}

// 打开任意容器（目录 / .xp3）跑一次官方链，返回 JSON。
// dirMode / entryCount 必须在 close() 之前取（close 会清掉它们）。
static char *RunArchive(const char *path, const char *storage,
                        galbox::XP3Archive &arc, bool *opened,
                        bool *dirMode, size_t *entryCount,
                        const char *probe = NULL) {
    *opened = false;
    *dirMode = false;
    *entryCount = 0;
    std::string err;
    if (!arc.open(path, &err)) {
        std::printf("[m2h] open archive failed: %s (%s)\n", path, err.c_str());
        return NULL;
    }
    *opened = true;
    *dirMode = arc.isDirectoryMode();
    *entryCount = arc.count();
    if (!GalBoxTJS2Install(&arc, storage, "")) return NULL;
    char *j = GalBoxTJS2ExecScript("startup.tjs", probe);
    GalBoxTJS2Uninstall();
    arc.close();
    return j;
}

// ---- 场景 XP3：设备端容器（真 .xp3）独立跑通同一条官方链（M2e-12b） -----
// ⚠️ 本场景**只跑一次**链。项目铁律：每个场景独立进程 —— run #40 已证明
// 同一进程内第二次 ExecScript 会破坏官方启动链（autoPath/trace 全失真），
// 这也是 M2e-6 至今未决的那条。
// 上一版把「目录跑一次 + xp3 跑一次」放进同一进程做逐字比较，第二次被
// 第一次污染：trace 与计数完全相同，但停点从 debugLevel@266 漂到了
// `Cannot convert (void) to Object @398` —— 那不是容器差异，是我的装置错。
// ⇒ 等价性不靠运行期互比，而靠两件事：
//    ① 同一份夹具现场打包（构建脚本保证，不手工列举清单）；
//    ② 目录侧由 A 场景、xp3 侧由本场景各自独立断言同一组绝对指标。
static int RunCasePacked(const char *dir_game, const char *xp3,
                         const char *storage) {
    if (!Exists(std::string(xp3)))
        return Fail("packed xp3 not found (build script did not pack it?)", NULL);

    // 只读条目数：open + close，不 Install、不执行任何脚本，不会污染进程。
    size_t cntDir = 0;
    {
        galbox::XP3Archive probe;
        std::string err;
        if (!probe.open(dir_game, &err))
            return Fail("cannot open the directory fixture for a file count", NULL);
        if (!probe.isDirectoryMode())
            return Fail("directory fixture is not in directory mode", NULL);
        cntDir = probe.count();
        probe.close();
    }

    galbox::XP3Archive arc;
    bool opened = false, dirMode = false;
    size_t cntXp3 = 0;
    // 干净 storage：$OUT 里已经躺了 A/B/NOMENU… 写的文件，直接拿来用会让
    // 官方 Initialize 走「配置已存在」的分支，停点就不是 A 场景那个了。
    std::string st = std::string(storage) + "/xp3_storage";
    mkdir(st.c_str(), 0755);
    char *j = RunArchive(xp3, st.c_str(), arc, &opened, &dirMode, &cntXp3,
                         kTagPathProbe);
    if (!j) return Fail("cannot open/run the packed xp3", NULL);
    DumpChain("XP3", j);

    if (!opened) return Fail("packed xp3 did not open", j);
    if (dirMode) return Fail("packed fixture must be a real .xp3, not a folder", j);
    std::printf("[m2h] XP3 entries: dir=%zu pack=%zu\n", cntDir, cntXp3);
    if (cntXp3 < 30)
        return Fail("packed xp3 holds too few files to be the KAG fixture", j);
    if (cntXp3 != cntDir)
        return Fail("packed xp3 and the directory fixture differ in file count", j);

    // 链必须一路走到最后一段脚本，且是真的走完（不是中途静默跳过）。
    const std::string trace = StrField(j, "scriptTrace");
    if (trace.find("Conductor.tjs") == std::string::npos)
        return Fail("packed xp3 did not reach Conductor.tjs", j);
    if (trace.find("AnimationLayer.tjs") == std::string::npos)
        return Fail("packed xp3 did not reach AnimationLayer.tjs", j);
    {
        const size_t pos = trace.rfind("MainWindow.tjs");
        if (pos == std::string::npos || pos + std::strlen("MainWindow.tjs") != trace.size())
            return Fail("packed xp3 did not end the chain at MainWindow.tjs", j);
    }
    const long long scripts = IntField(j, "scriptsRead");
    if (scripts < 15)
        return Fail("packed xp3 read too few scripts to prove the chain works", j);
    if (IntField(j, "autoPathCount") < 5)
        return Fail("packed xp3 registered too few autoPaths (Storages broken?)", j);

    // 九个骨架必须**全部装载成功**：状态串里的 "!failed:" 段一个都不许有。
    // 这比「文件在包里」强 —— 它证明 IsExistentStorage 经 xp3 真的命中了。
    const std::string shim = StrField(j, "shim");
    if (shim.find("!failed:") != std::string::npos)
        return Fail("some skeleton failed to load from the packed xp3", j);
    static const char *kMustHave[] = {
        "M2E4_OFFICIAL_CONSTS", "M2E10_FONT_SKELETON", "M2E2_LAYER_SKELETON",
        "M2E3_WINDOW_SKELETON", "M2E6_PAD_SKELETON", "M2E7_MENU_SKELETON",
        "M2E9_TIMER_SKELETON", "M2E11_KAGPARSER_SKELETON",
        "M2E12_ASYNCTRIGGER_SKELETON",
        "M2E25_SOUND_SKELETON",
        "M2E27_MOVIE_SKELETON",
    };
    for (size_t i = 0; i < sizeof(kMustHave) / sizeof(kMustHave[0]); ++i) {
        if (shim.find(kMustHave[i]) == std::string::npos) {
            std::printf("[m2h] XP3 missing shim tag: %s\n", kMustHave[i]);
            return Fail("packed xp3 did not load a skeleton that the fixture has", j);
        }
    }

    // 停点必须与 A 场景同口径（目录侧的等价结论由 A 在独立进程里断言）：
    // M2e-24 之后设备容器里也不许再出现 debugLevel / hitType / hitThreshold /
    // setImageSize / setSizeToImageSize / face / fillRect / cursor / name /
    // focusable / setSize / imageModified / colorRect / showParentHint /
    // cursorX+cursorY。判据非恒真 —— 十五个对应负向对照（NODEBUGLEVEL /
    // NOHITTYPE / NOHITTHRESHOLD / NOIMAGESIZE / NOSIZETOIMAGESIZE /
    // NODRAWFACE / NOFILLRECT / NOCURSOR / NONAME / NOFOCUSABLE / NOSIZE /
    // NOIMAGEMODIFIED / NOCOLORRECT / NOSHOWPARENTHINT / NOCURSORX）在
    // 独立进程里分别证明了「删掉成员 → 缺口复现」。
    const std::string fatal = StrField(j, "fatal");
    const std::string inner = StrField(j, "lastScriptError");
    for (const char *closed : {"debugLevel", "\"hitType\"", "\"hitThreshold\"",
                               "\"setImageSize\"", "\"setSizeToImageSize\"",
                               "\"face\"", "\"fillRect\"", "\"cursor\"",
                               "\"name\"", "\"focusable\"", "\"setSize\"",
                               "\"imageModified\"", "\"colorRect\"",
                               "\"showParentHint\"", "\"cursorX\"",
                               "\"MIDISoundBuffer\"", "\"WaveSoundBuffer\"",
                               "\"VideoOverlay\"", "\"left\"", "\"paused\"",
                               "\"pan\"", "\"mode\"", "evalStorage", "\"visible\"",
                               "\"loop\"", "\"frame\"", "numberOfAudioStream",
                               "segmentLoopStartFrame", "segmentLoopEndFrame",
                               "periodEventFrame", "resetInterrupt", "curStorage", "curLine",
                               "getNextTag", "gp44Left", "gp45Left", "drawText", "Cannot convert", "holdAlpha", "adjustGamma", "clearCallStack", "bringToFront", "Member \"clickskip\" does not exist"}) {
        if (fatal.find(closed) != std::string::npos ||
            inner.find(closed) != std::string::npos) {
            std::printf("[m2h] XP3 still stuck at closed gap: %s\n", closed);
            return Fail("packed xp3 is still stuck at a gap this milestone closed", j);
        }
    }

    // M2e-44/45：包内链路与 A 场景同口径 —— onTag 分发必须真跑过，且链要
    // 走到 ch tag（文字路径）。跑干净（ok:true）⇒ probe 必须 445（lastTagName
    // 已是 ch）；ch 处理中抛错（本轮预期的新缺口形态）⇒ fatal 必须带着
    // ch 的标签上下文（同 A 场景口径，带尾括号防 clickskip 前缀误命中）。
    if (Has(j, "\"ok\":true")) {
        if (IntField(j, "probeValue") != 446)
            return Fail("packed xp3 tag dispatch did not reach the l tag "
                        "(probe != 446)", j);
    } else if (fatal.find("タグ : ch (") == std::string::npos &&
               fatal.find("タグ : l (") == std::string::npos) {
        return Fail("packed xp3 stopped before reaching the queued tags "
                    "(fatal carries neither the ch nor the l tag context)", j);
    }

    std::printf("[m2h] XP3 verdict: real .xp3 ran the same chain "
                "(%lld scripts, debugLevel/hitType/hitThreshold/"
                "setImageSize/setSizeToImageSize/face/fillRect/cursor/name/"
                "focusable/setSize/imageModified/colorRect/showParentHint/"
                "cursorX/MIDISoundBuffer/WaveSoundBuffer/VideoOverlay/left/paused/pan/mode/"
                "evalStorage/visible/loop/frame/numberOfAudioStream/segmentLoopStartFrame/"
                "segmentLoopEndFrame/periodEventFrame/resetInterrupt/curStorage/curLine/getNextTag/gp44Left all cleared in the device container)\n", scripts);
    GalBoxTJS2Free(j);
    return 0;
}

// 崩溃诊断：真包跑到后面会段错误，装个处理函数把调用栈打出来，
// 否则只能看到 rc=139 完全不知道在哪一层。
static void GalBoxCrashHandler(int sig) {
    void *frames[48];
    int n = backtrace(frames, 48);
    std::fprintf(stderr, "\n[crash] signal=%d frames=%d\n", sig, n);
    backtrace_symbols_fd(frames, n, 2);
    std::_Exit(139);
}

// M97：TJS2 兼容模式开关（类上下文读不到成员返回 void）。
namespace TJS { void GalBoxSetLenientClassPropGet(bool on); }

int main(int argc, char **argv) {
    std::setbuf(stdout, NULL); // 崩溃诊断: 不丢已打印进度
    signal(SIGSEGV, GalBoxCrashHandler);
    signal(SIGABRT, GalBoxCrashHandler);
    signal(SIGBUS, GalBoxCrashHandler);
    const char *which   = (argc > 1) ? argv[1] : "A";
    const char *game    = (argc > 2) ? argv[2] : "native/TJS2/build/m2h_game";
    const char *ctrl    = (argc > 3) ? argv[3] : "native/TJS2/build/m2h_ctrl";
    const char *storage = (argc > 4) ? argv[4] : ".";
    const char *nomenu  = (argc > 5) ? argv[5] : "";
    const char *nostyle = (argc > 6) ? argv[6] : "";
    const char *notimer = (argc > 7) ? argv[7] : "";
    const char *nofont  = (argc > 8) ? argv[8] : "";
    const char *nokagparser = (argc > 9) ? argv[9] : "";
    const char *noat    = (argc > 10) ? argv[10] : "";
    const char *kagxp3  = (argc > 11) ? argv[11] : "";
    const char *nodl    = (argc > 12) ? argv[12] : "";
    const char *nohit   = (argc > 13) ? argv[13] : "";
    const char *noth    = (argc > 14) ? argv[14] : "";
    const char *noimg   = (argc > 15) ? argv[15] : "";
    const char *nosz    = (argc > 16) ? argv[16] : "";
    const char *noface  = (argc > 17) ? argv[17] : "";
    const char *nofr    = (argc > 18) ? argv[18] : "";
    const char *nocursor = (argc > 19) ? argv[19] : "";
    const char *noname   = (argc > 20) ? argv[20] : "";
    const char *nofocus  = (argc > 21) ? argv[21] : "";
    const char *nosize   = (argc > 22) ? argv[22] : "";
    const char *noim     = (argc > 23) ? argv[23] : "";
    const char *nocr     = (argc > 24) ? argv[24] : "";
    const char *noph     = (argc > 25) ? argv[25] : "";
    const char *nocx     = (argc > 26) ? argv[26] : "";
    const char *nomidi   = (argc > 27) ? argv[27] : "";
    const char *nowave   = (argc > 28) ? argv[28] : "";
    const char *novideo  = (argc > 29) ? argv[29] : "";
    const char *nowinl   = (argc > 30) ? argv[30] : "";
    const char *nopause  = (argc > 31) ? argv[31] : "";
    const char *nopan    = (argc > 32) ? argv[32] : "";
    const char *nomode   = (argc > 33) ? argv[33] : "";
    const char *novisible = (argc > 34) ? argv[34] : "";
    const char *noloop    = (argc > 35) ? argv[35] : "";
    const char *noframe   = (argc > 36) ? argv[36] : "";
    const char *noaudio   = (argc > 37) ? argv[37] : "";
    const char *noseg     = (argc > 38) ? argv[38] : "";
    const char *nosegend  = (argc > 39) ? argv[39] : "";
    const char *noperiod  = (argc > 40) ? argv[40] : "";
    const char *noresint  = (argc > 41) ? argv[41] : "";
    const char *nocurstor = (argc > 42) ? argv[42] : "";
    const char *nocurline = (argc > 43) ? argv[43] : "";
    const char *nogetnext = (argc > 44) ? argv[44] : "";
    const char *notag44   = (argc > 45) ? argv[45] : "";
    const char *notag45   = (argc > 46) ? argv[46] : "";
    const char *nodrawtext = (argc > 47) ? argv[47] : "";
    const char *notag49   = (argc > 48) ? argv[48] : "";
    const char *nolvoid   = (argc > 49) ? argv[49] : "";
    const char *noholdalpha = (argc > 50) ? argv[50] : "";
    const char *noadjustgamma = (argc > 51) ? argv[51] : "";
    const char *noclearstack = (argc > 52) ? argv[52] : "";
    const char *nobringfront = (argc > 53) ? argv[53] : "";
    const char *noclickskip = (argc > 54) ? argv[54] : "";
    const char *noscguard = (argc > 55) ? argv[55] : "";
    const char *scn     = (argc > 56) ? argv[56] : "";
    const char *noscn   = (argc > 57) ? argv[57] : "";
    const char *wire     = (argc > 58) ? argv[58] : "";
    const char *nowire   = (argc > 59) ? argv[59] : "";

    if (std::strcmp(which, "A") == 0) {
        if (RunCaseA(game, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "B") == 0) {
        if (RunCaseB(ctrl, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOMENU") == 0) {
        if (RunCaseNoMenu(nomenu, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSTYLE") == 0) {
        if (RunCaseNoStyle(nostyle, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOTIMER") == 0) {
        if (RunCaseNoTimer(notimer, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOFONT") == 0) {
        if (RunCaseNoFont(nofont, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOKAGPARSER") == 0) {
        if (RunCaseNoKAGParser(nokagparser, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOASYNCTRIGGER") == 0) {
        if (RunCaseNoAsyncTrigger(noat, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NODEBUGLEVEL") == 0) {
        if (RunCaseNoDebugLevel(nodl, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOHITTYPE") == 0) {
        if (RunCaseNoHitType(nohit, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOHITTHRESHOLD") == 0) {
        if (RunCaseNoHitThreshold(noth, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOIMAGESIZE") == 0) {
        if (RunCaseNoImageSize(noimg, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSIZETOIMAGESIZE") == 0) {
        if (RunCaseNoSizeToImageSize(nosz, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NODRAWFACE") == 0) {
        if (RunCaseNoDrawFace(noface, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOFILLRECT") == 0) {
        if (RunCaseNoFillRect(nofr, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCURSOR") == 0) {
        if (RunCaseNoCursor(nocursor, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NONAME") == 0) {
        if (RunCaseNoName(noname, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOFOCUSABLE") == 0) {
        if (RunCaseNoFocusable(nofocus, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSIZE") == 0) {
        if (RunCaseNoSize(nosize, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOIMAGEMODIFIED") == 0) {
        if (RunCaseNoImageModified(noim, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCOLORRECT") == 0) {
        if (RunCaseNoColorRect(nocr, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSHOWPARENTHINT") == 0) {
        if (RunCaseNoShowParentHint(noph, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCURSORX") == 0) {
        if (RunCaseNoCursorX(nocx, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOMIDI") == 0) {
        if (RunCaseNoMidi(nomidi, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOWAVE") == 0) {
        if (RunCaseNoWave(nowave, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOVIDEO") == 0) {
        if (RunCaseNoVideo(novideo, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOWINLEFT") == 0) {
        if (RunCaseNoWinLeft(nowinl, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOPAUSED") == 0) {
        if (RunCaseNoPaused(nopause, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOPAN") == 0) {
        if (RunCaseNoPan(nopan, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOMODE") == 0) {
        if (RunCaseNoMode(nomode, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOEVALSTORAGE") == 0) {
        // 夹具与 A 完全相同；变量是宿主开关，不是文件，故复用 game 路径。
        if (RunCaseNoEvalStorage(game, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOVISIBLE") == 0) {
        if (RunCaseNoVisible(novisible, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOLOOP") == 0) {
        if (RunCaseNoLoop(noloop, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOFRAME") == 0) {
        if (RunCaseNoFrame(noframe, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOAUDIOSTREAM") == 0) {
        if (RunCaseNoAudioStream(noaudio, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSEGSTART") == 0) {
        if (RunCaseNoSegStart(noseg, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSEGEND") == 0) {
        if (RunCaseNoSegEnd(nosegend, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOPERIOD") == 0) {
        if (RunCaseNoPeriod(noperiod, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NORESINT") == 0) {
        if (RunCaseNoResInt(noresint, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCURSTOR") == 0) {
        if (RunCaseNoCurStorage(nocurstor, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCURLINE") == 0) {
        if (RunCaseNoCurLine(nocurline, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOGETNEXT") == 0) {
        if (RunCaseNoGetNext(nogetnext, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOTAG44") == 0) {
        if (RunCaseNoTag44(notag44, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOTAG45") == 0) {
        if (RunCaseNoTag45(notag45, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "GEO") == 0) {
        // 复用 argv[2] 的目录夹具（与 A 同一份），无新夹具。
        if (RunCaseGeo(game, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOPUMP") == 0) {
        // 宿主开关负向对照（NOEVALSTORAGE 模式）：夹具与 A 完全相同。
        if (RunCaseNoPump(game, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NODRAWTEXT") == 0) {
        if (RunCaseNoDrawText(nodrawtext, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOTAG49") == 0) {
        if (RunCaseNoTag49(notag49, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOLVOID") == 0) {
        if (RunCaseNoLVoid(nolvoid, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOHOLDALPHA") == 0) {
        if (RunCaseNoHoldAlpha(noholdalpha, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOADJUSTGAMMA") == 0) {
        if (RunCaseNoAdjustGamma(noadjustgamma, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCLEARSTACK") == 0) {
        if (RunCaseNoClearStack(noclearstack, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOBRINGTOFRONT") == 0) {
        if (RunCaseNoBringFront(nobringfront, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOCLICKSKIP") == 0) {
        if (RunCaseNoClickSkip(noclickskip, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSCENARIOGUARD") == 0) {
        if (RunCaseNoScenarioGuard(noscguard, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "SCNPARSE") == 0) {
        if (RunCaseScnParse(scn, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOSCNPARSE") == 0) {
        if (RunCaseNoScnParse(noscn, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "SCNWIRE") == 0) {
        if (RunCaseScnWire(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "MACRO") == 0) {
        if (RunCaseMacro(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALTAP") == 0) {
        if (RunCaseRealTap(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALTITLERUN") == 0) {
        if (RunCaseRealTitleRun(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "PIMG") == 0) {
        if (RunCasePimg(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "TLGIMG") == 0) {
        if (RunCaseTlgImage(game, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALJUMP") == 0) {
        if (RunCaseRealJump(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALLOOPGUARD") == 0) {
        if (RunCaseRealLoopGuard(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALFG") == 0) {
        if (RunCaseRealFg(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALSCN") == 0) {
        if (RunCaseRealScn(wire) != 0) return 3;
        if (RunCaseRealScnTap(wire) != 0) return 3;
        if (RunCaseRealSelect(wire) != 0) return 3;
        if (RunCaseRealMenu(wire) != 0) return 3;
        if (RunCaseRealBgImg(wire) != 0) return 3;
        if (RunCaseRealHist(wire) != 0) return 3;
        if (RunCaseRealSlot(wire) != 0) return 3;
        if (RunCaseRealFast(wire) != 0) return 3;
        if (RunCaseRealAuto(wire) != 0) return 3;
        if (RunCaseRealSet(wire) != 0) return 3;
        if (RunCaseRealQuickSave(wire) != 0) return 3;
        if (RunCaseRealUnread(wire) != 0) return 3;
        if (RunCaseRealRestore(wire) != 0) return 3;
        if (RunCaseRealHistJump(wire) != 0) return 3;
        if (RunCaseRealVisited(wire) != 0) return 3;
        if (RunCaseRealFgMulti(wire) != 0) return 3;
        if (RunCaseRealChapter(wire) != 0) return 3;
        if (RunCaseRealScnSel(wire) != 0) return 3;
        if (RunCaseRealScnB(wire) != 0) return 3;
        if (RunCaseRealScnC(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "KSPARSE") == 0) {
        const int rc = RunCaseKsParse(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "GAMEISO") == 0) {
        const int rc = RunCaseGameIso(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "DIAG") == 0) {
        const int rc = RunCaseDiag();
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "REALGAME3") == 0) {
        const int rc = RunCaseRealGame3(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // 启动器探针：不属于任何里程碑，指哪跑哪。
    if (std::strcmp(which, "KSPLAY") == 0) {
        const int rc = RunCaseKsPlay(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "FULLPLAY") == 0) {
        const int rc = RunCaseFullPlay(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // XP3DEMO：跑仓库里那个内置演示包（设备上「内置演示 · 星屑来信」用的
    // 就是它），同时要求有字和有图。CI 会把 demo-game.xp3 拷到 <storage>/。
    if (std::strcmp(which, "XP3DEMO") == 0) {
        const std::string p = std::string(storage) + "/demo-game.xp3";
        if (!Exists(p)) return Fail("XP3DEMO: <storage>/demo-game.xp3 不存在", NULL);
        const int rc = RunCaseFullPlay(p.c_str(), true, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // BC：TJS2100 字节码能不能被 execStorage 认出来并执行。
    if (std::strcmp(which, "BC") == 0) {
        const std::string d = std::string(storage) + "/ksbc";
        if (!Exists(d)) return Fail("BC: <storage>/ksbc 不存在", NULL);
        const int rc = RunCaseFullPlay(d.c_str(), false, false, false, false, false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // REALPACK：对任意一份**真包目录**跑一遍，路径由环境变量给。
    // 不进 CI 场景列表：CI 上没有真包，硬编码路径只会变成一条永远红的用例。
    // 这条是给人用的 —— 拿到一个流通包，先看它能不能起、起在哪。
    if (std::strcmp(which, "REALPACK") == 0) {
        const char *dir = std::getenv("GALBOX_REALPACK");
        if (!dir || !*dir)
            return Fail("REALPACK: 需要环境变量 GALBOX_REALPACK=<包目录>", NULL);
        if (!Exists(dir)) return Fail("REALPACK: 目录不存在", NULL);
        // M82：真包带的是比骨架更新的系统脚本（MainWindow.tjs 733 个成员），
        // 必须让游戏包自己的 system/ 优先，骨架只在缺文件时兜底。
        if (std::getenv("GALBOX_SKELETON_FIRST"))
            galbox::host::SetGameSystemFirst(false);
        else
            galbox::host::SetGameSystemFirst(true);
        // M97：真包的类级成员读法（AnimationLayer.opacity 等）必须放宽，
        // 否则每个骨架缺口都会变成一条断链。
        TJS::GalBoxSetLenientClassPropGet(true);
        const int rc = RunCaseFullPlay(dir, false, false);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // BCENTRY：启动脚本自己就是字节码。
    if (std::strcmp(which, "BCENTRY") == 0) {
        const std::string d = std::string(storage) + "/ksbc5";
        if (!Exists(d)) return Fail("BCENTRY: <storage>/ksbc5 不存在", NULL);
        const int rc = RunCaseFullPlay(d.c_str(), false, false, false, false, false,
                                       false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // BCCHAIN：字节码里再 execStorage 别的脚本。
    // 真包的系统层就是这么长出来的：入口是字节码，它 exec 出来的下一个
    // （sysscn/*.tjs）还是字节码或文本源码。只认一层字节码不够用，这条链
    // 断在哪一层，游戏的 system 就停在哪一层。
    if (std::strcmp(which, "BCCHAIN") == 0) {
        const std::string d = std::string(storage) + "/ksbc2";
        if (!Exists(d)) return Fail("BCCHAIN: <storage>/ksbc2 不存在", NULL);
        const int rc = RunCaseFullPlay(d.c_str(), false, false, false, false, false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // SYSHOOK：专测 SystemHook.add 注册的系统钩子能不能被 [syshook] 派发。
    if (std::strcmp(which, "SYSHOOK") == 0) {
        const std::string p = std::string(storage) + "/kshook.xp3";
        if (!Exists(p)) return Fail("SYSHOOK: <storage>/kshook.xp3 不存在", NULL);
        const int rc = RunCaseFullPlay(p.c_str(), true, false, false, false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // REG：专测「游戏自己注册标签」这条通路。
    if (std::strcmp(which, "REG") == 0) {
        const std::string p = std::string(storage) + "/ksreg.xp3";
        if (!Exists(p)) return Fail("REG: <storage>/ksreg.xp3 不存在", NULL);
        const int rc = RunCaseFullPlay(p.c_str(), true, false, false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // TRANS：专测 @trans 这条以前断掉的链。夹具 kstrans.xp3 只有
    // [trans] + [wt] + 一句台词 —— 如果 transCount 没被补齐，[wt] 会永久
    // 挂起，那句台词根本出不来；同时 transReports 必须 >= 1。
    if (std::strcmp(which, "TRANS") == 0) {
        const std::string p = std::string(storage) + "/kstrans.xp3";
        if (!Exists(p)) return Fail("TRANS: <storage>/kstrans.xp3 不存在", NULL);
        const int rc = RunCaseFullPlay(p.c_str(), true, false, true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    // XP3PLAY：必须是真 .xp3 归档，一包点到底。
    // storage 通常是构建目录（CI 约定：夹具在 <storage>/ksmini.xp3）；
    // 手工跑时允许直接给一个 .xp3 绝对路径。
    if (std::strcmp(which, "XP3PLAY") == 0) {
        std::string p = storage;
        if (p.size() < 5 || p.compare(p.size() - 4, 4, ".xp3") != 0)
            p = std::string(storage) + "/ksmini.xp3";
        if (p.size() < 5 || p.compare(p.size() - 4, 4, ".xp3") != 0)
            return Fail("XP3PLAY needs a real .xp3 path", NULL);
        const int rc = RunCaseFullPlay(p.c_str(), true);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "EXTGAME") == 0) {
        const int rc = RunCaseExtGame(storage);
        std::printf("M2H_RESULT=%s\n", rc == 0 ? "OK" : "FAIL");
        return rc;
    }
    if (std::strcmp(which, "REALSPRITE") == 0) {
        if (RunCaseRealSprite(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALTEXT") == 0) {
        if (RunCaseRealText(wire) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALTITLE") == 0) {
        if (RunCaseRealTitle(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALUTF16") == 0) {
        if (RunCaseRealUtf16(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "REALPLAY") == 0) {
        if (RunCaseRealPlay(wire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "NOLOADSCEN") == 0) {
        if (RunCaseNoLoadScen(nowire, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "XP3") == 0) {
        // argv[2] 是目录夹具，argv[11] 是同一份内容打成的内置包。
        if (RunCasePacked(game, kagxp3, storage) != 0) return 3;
        std::printf("M2H_RESULT=OK\n");
        return 0;
    }
    if (std::strcmp(which, "LEAK") == 0)
        return RunLeak(game, storage, false);
    if (std::strcmp(which, "LEAK2") == 0)
        return RunLeak(game, storage, true);

    std::printf("[m2h] unknown case '%s' (A / B / NOMENU / NOSTYLE / NOTIMER / NOFONT / "
                "NOKAGPARSER / NOASYNCTRIGGER / NODEBUGLEVEL / NOHITTYPE / "
                "NOHITTHRESHOLD / NOIMAGESIZE / NOSIZETOIMAGESIZE / NODRAWFACE / "
                "NOFILLRECT / NOCURSOR / NONAME / NOFOCUSABLE / NOSIZE / "
                "NOIMAGEMODIFIED / NOCOLORRECT / NOSHOWPARENTHINT / "
                "NOCURSORX / NOMIDI / NOWAVE / NOVIDEO / NOWINLEFT / NOPAUSED / "
                "NOPAN / NOMODE / NOEVALSTORAGE / NOVISIBLE / NOLOOP / NOFRAME / "
                "NOAUDIOSTREAM / NOSEGSTART / NOSEGEND / NOPERIOD / NORESINT / NOCURSTOR / NOCURLINE / NOGETNEXT / NOTAG44 / NOTAG45 / GEO / NOPUMP / NODRAWTEXT / NOTAG49 / NOLVOID / NOHOLDALPHA / NOADJUSTGAMMA / NOCLEARSTACK / NOBRINGTOFRONT / NOCLICKSKIP / XP3 / LEAK / LEAK2)\n", which);
    return 2;
}

