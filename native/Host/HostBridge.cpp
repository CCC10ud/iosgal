// HostBridge.cpp — Milestone 1c / 2a / 2b / 2c：把官方 TJS2 引擎接进 iOS app 的适配层
//
// M1b 只证明 iOS 链接器能解析 TJS2 符号；M1c 要求：
//   1) 打开游戏包时安装宿主（4 个流工厂桥到 XP3Archive/Documents/bundle）；
//   2) 构造 tTJS 引擎、求值表达式；
//   3) 通过 TJS2 脚本 Array.load / Array.save 真正回调宿主读写；
//   4) 把计数与结果以 JSON 送回 Swift UI。
//
// M2a 再往前一步：注册官方启动链的第一个原生静态类 `Scripts`，实现
// `Scripts.execStorage(path)` —— 官方 startup.tjs 唯一做的事就是调它。
// 这让 TJS2 能从游戏包读 .tjs 脚本并递归执行，而不只是 eval 表达式。
//
// M2b 补官方启动链的第二个原生类 `Storages`：Initialize.tjs 开头连调 13 次
// addAutoPath("system/") 等，之后所有 execStorage 都传短文件名。没有 autoPath
// 解析就找不到任何系统脚本。同时给 execStorage 加存在性检查 —— 宿主流工厂
// 对缺失文件返回「空流」（为兼容官方 Array.load），若不检查，缺失脚本会被
// 静默当空脚本执行，把「加载失败」伪装成「加载成功」。
//
// M2c 补官方启动链第三段：`System` 与 `Debug` 两个原生静态类。
// 对着官方 kag3/template/system/Initialize.tjs 的真实语句一条条实现，而不是
// 按文档猜。这一轮的目标不是"跑通 KAG"，而是让**官方 Initialize.tjs 原文**
// 真正执行起来，并把执行停在哪一句、因为什么停下来如实报出来。
//
// 关键发现（决定了 M2c 的边界）：官方 `TJS_NO_REGEXP` 只影响 tjs.cpp:183 是否注册
// 全局 `RegExp` 类，词法器照常把 /[^A-Za-z]/g 解析成 REGEXP token，编译期不报错，
// 只有**执行到那一行**才会因找不到全局 RegExp 而失败。
//
// M2d 拆掉这个阻塞点：不再定义 TJS_NO_REGEXP，改用 GalBox 用 std::regex 重写的
// 正则层（native/TJS2/src/tjsRegExp.{h,cpp}，见 PATCHES.md P7）。于是
//   ① tjs.cpp 把全局 RegExp 类注册进 Global（`new RegExp()`、正则字面量都活）；
//   ② tjsArray.cpp 的「regexp 参与 split」分支恢复编译（`"a,b".split(/,/)`）；
//   ③ 官方 Initialize.tjs 那句 `System.exePath.replace(/[^A-Za-z]/g,'_')`
//      能真正算出键值 —— 本轮把它记进 JSON 的 appLockKey 当硬判据。
//
// M2e-1 把官方 kag3/template/system/ 的 28 个文件（20 个 .tjs + Config.~new +
// 7 个 png/asd）按 git blob 原始字节全量 vendoring。目的不是「跑通 KAG」，而是
// 把 run #32 的阻塞点（Storages: script not found via autoPath: KAGLayer.tjs）
// 从「缺文件」逼成「缺原生类」：脚本能被真实读到并解析，才会暴露
// `class KAGLayer extends Layer` 里 Layer 未实现这一真正的下一步工作。
// 为此新增 scriptTrace —— 只在**成功打开流并读到正文之后**追加短名，
// 所以「文件没找到」和「文件读到了但执行失败」在诊断里能分开，不会混为一谈。
//
// 由 build_tjs2_test.sh（macOS host，真跑自测）与 build_tjs2_ios.sh
// （iphoneos arm64，编 .o 供 app 链接）用同一套 flags 编译。

#include "HostBridge.h"

#include "tjsCommHead.h"
#include "tjs.h"
#include "tjsArray.h"
#include "tjsDictionary.h"
#include "tjsObject.h"
#include "tjsNative.h"
#include "tjsErrorDefs.h"
#include "tjsError.h"
#include "HostInterface.hpp"
#include "XP3Archive.hpp"
#include "ScnEngine.hpp"
#include "KagEngine.hpp"
#include "SpriteLoader.hpp"
#include "TlgDecoder.h"
#include "ShimSources.h"

// M127e：TJS2 执行深度（全局包装定义在 tjsInterCodeExec.cpp）
int GalBoxExecDepth();

#include <chrono>
#include <ctime>
#include <algorithm>
#include <set>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>
#include <map>
#include <vector>
#include <zlib.h>

// 官方 TJS_BEGIN_NATIVE_METHOD_DECL 等宏展开时使用未限定的 tjs_error /
// tTJSVariant / TJSCreateNativeClassMethod，因此需要在本编译单元引入 TJS 命名空间。
using namespace TJS;

// M129：从某个层的绘制流里拼出「当前这一句」。定义在文件后段（LastText
// 那一带），这里先声明 —— 清屏时要先把这句话抄下来再清 ops。
static std::string GbRebuildLayerText(int gid);
// M271：正文里「菜单」按钮与菜单面板的状态（宿主直画）。
// 声明放这里是因为 native 方法表在文件中部、面板绘制在文件后部，
// 两边都要能看到它们。
// ⚠️ 必须显式 -1：静态存储是零初始化，`gMenuPanelGid` 留 0 会被当成
// 「层已存在」，快照第一拍就在空场景里造出一个 480×0 的空层
// （M1v 自测「install 前快照为空」因此一直红，CI 出包卡死在这条）。
static int gMenuBtnGid = -1;    // 「菜单」按钮层 id（GbRenderDialogue 里建）
static int gMenuPanelGid = -1;  // 菜单面板层 id
static int gMenuOpen;        // 1 = 菜单面板开着（TJS 通过 note 上报）
static void GbUiPanelSync();
static void GbUiPanelParse(const std::string &payload);

static void GbRenderDialogue(const std::string &who, const std::string &text);

namespace {

using TJS::tTJS;
using TJS::tTJSVariant;

// JSON 里这个固定标记会被编进 app 二进制：CI 用 strings 检查它，
// 就能证明 HostBridge_ios.o 真的被链接进去了（而不是只链了 libtjs2.a）。
const char kBuildTag[] = "M1C_HOST_v1";

std::wstring Utf8ToWide(const char *s) {
    std::wstring out;
    if (!s) return out;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(s);
    while (*p) {
        uint32_t cp = 0;
        int extra = 0;
        if (*p < 0x80) {
            cp = *p++;
        } else if ((*p & 0xE0) == 0xC0) {
            cp = (*p++ & 0x1F); extra = 1;
        } else if ((*p & 0xF0) == 0xE0) {
            cp = (*p++ & 0x0F); extra = 2;
        } else if ((*p & 0xF8) == 0xF0) {
            cp = (*p++ & 0x07); extra = 3;
        } else {
            cp = 0xFFFD; ++p;
        }
        for (int i = 0; i < extra && (*p & 0xC0) == 0x80; ++i)
            cp = (cp << 6) | (*p++ & 0x3F);
        out.push_back(static_cast<wchar_t>(cp));
    }
    return out;
}

std::string WideToUtf8(const wchar_t *s) {
    std::string out;
    if (!s) return out;
    while (*s) {
        uint32_t cp = static_cast<uint32_t>(*s++);
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string JsonEscape(const char *s) {
    std::string out;
    if (!s) return out;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p) {
        char buf[8];
        switch (*p) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (*p < 0x20) { std::snprintf(buf, sizeof(buf), "\\u%04x", *p); out += buf; }
                else out += static_cast<char>(*p);
        }
    }
    return out;
}

char *DupString(const std::string &s) {
    char *p = static_cast<char *>(std::malloc(s.size() + 1));
    if (p) std::memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

// 拼 JSON 时统一用这个缓冲区，避免引入 JSON 库。
std::string MakeResult(bool ok, const char *reason, long long evalValue,
                       const char *probe, unsigned readDelta, unsigned writeDelta) {
    char num[256];
    std::string s = "{\"ok\":";
    s += ok ? "true" : "false";
    std::snprintf(num, sizeof(num), "%d.%d.%d",
                  (int)TJS::TJSVersionMajor, (int)TJS::TJSVersionMinor,
                  (int)TJS::TJSVersionRelease);
    s += ",\"version\":\"" + std::string(num) + "\"";
    std::snprintf(num, sizeof(num), "%lld", evalValue);
    s += ",\"eval\":" + std::string(num);
    s += ",\"probe\":\"" + JsonEscape(probe ? probe : "") + "\"";
    s += ",\"hostReadDelta\":" + std::to_string(readDelta);
    s += ",\"hostWriteDelta\":" + std::to_string(writeDelta);
    s += ",\"build\":\"" + std::string(kBuildTag) + "\"";
    s += ",\"reason\":\"" + JsonEscape(reason ? reason : "") + "\"";
    s += "}";
    return s;
}

// ---- M2c：System / Debug 的状态与诊断 -----------------------------------
// 这些状态全部是「一次 execScript 运行内」的观测值，由 GalBoxTJS2ExecScript
// 在开始前清零，结束后写进返回的 JSON。放在 MakeExecResult 之前定义，
// 是因为结果拼装要直接读它们（避免再加一堆函数参数）。
struct SystemState {
    std::string exePath;      // 官方语义：游戏根目录（带尾部斜杠）
    std::string title;
    std::string lastInform;
    std::string lastArgument;
    std::string appLockKey;   // createAppLock 收到的键值（M2d：由脚本侧正则算出）
    // M83：System.setArgument/getArgument 的键值表。真包 startup.tjs 用
    // System.setArgument("-hdresomode", "1080") 设分辨率，system.tjs 再读回来。
    std::map<std::wstring, std::wstring> arguments;
    // M73：真包 system/Initialize.tjs 一进来就碰这三个。
    // 缺了它们不是「少个字段」，而是脚本在这个对象上第一个成员访问就抛，
    // 整个 Initialize 链直接断在第二行 —— 也就是说真包的系统层从来没起来过。
    std::string convertMode;      // 官方："Planet" 等，控制字符变换模式
    bool debugWindowEnabled;      // 官方：是否开调试窗口（iOS 上没有窗口，纯记录）
    bool eventDisabled;
    bool exitRequested;
    bool appLockGranted;
    bool exceptionHandlerSet;
    unsigned tickCalls;
    unsigned informCalls;
    unsigned continuousHandlers;
    unsigned getKeyStateCalls;
    tTJSVariant exceptionHandler;   // 脚本赋进来的函数对象，由 tTJSVariant 管引用计数

    SystemState()
        : debugWindowEnabled(false), eventDisabled(false), exitRequested(false),
          appLockGranted(false),
          exceptionHandlerSet(false), tickCalls(0), informCalls(0),
          continuousHandlers(0), getKeyStateCalls(0) {}
};

struct DebugState {
    unsigned messageCalls;
    unsigned noticeCalls;
    unsigned logAsErrorCalls;
    std::string last;                 // 最后一条，UI 用
    std::string logLocation;          // 官方 Debug.logLocation（M2e-3 补）
    std::vector<std::string> lines;   // 最多 kDebugKeep 条，防止长跑吃内存

    DebugState() : messageCalls(0), noticeCalls(0), logAsErrorCalls(0) {}
};

const size_t kDebugKeep = 64;

SystemState gSys;
DebugState gDbg;

// 异常定位：TJS2 抛异常时把源码块名/行号/正文都带出来。
// M1c/M2a 早期只报一句 "exception while executing entry script"，
// 结果 run #17 的真根因（Array 构造参数错）被这句话藏了整整一轮。
std::string gFatalMessage;    // TJS 侧描述信息
std::string gFatalBlock;      // 出错的脚本名
long long gFatalLine = -1;    // 出错行号（1 起）
std::string gFatalException;  // throw new Exception("...") 里的正文
// 宿主侧记录的最内层失败原因（例："Storages: script not found via autoPath: X"）。
// 必须声明在 MakeExecResult 之前 —— 结果拼装要直接读它。
std::string gLastScriptError;

// execStorage 的两种计数：Attempts = 被脚本调用（进入方法即计），
// Calls = 内层脚本成功跑完。必须分开 —— 只有 Calls 的话，
// 「调用了但内层抛异常」与「压根没调用」无法区分（run #24 踩过）。
unsigned gExecStorageAttempts = 0;
// M71：TJS2100 字节码加载成功的次数（真包系统层几乎全是字节码）。
unsigned gByteCodeLoads = 0;

// M2e-32：Scripts.evalStorage 的注册开关与调用计数。声明在 MakeExecResult
// 之前 —— 诊断 JSON（MakeExecResult）要读它们，定义处在本文件下方 Scripts
// 类声明区。默认 enabled=true（app 侧恒带该方法），负向对照用 C API 关掉。
bool gEvalStorageEnabled = true;
unsigned gEvalStorageCalls = 0;

// M2e-47：宿主空闲泵开关。官方 atmAtIdle 的 AsyncTrigger 靠主事件循环
// 空闲时重发被 -5 后回し的标签（Conductor.tjs case -5 的 oneshot.trigger()
// 在 inProcessing=false 之前同步执行，会被再入门卫吞掉）—— GalBox 宿主
// 没有事件泵，标签会永远挂在 pendings 里（M2e-46 GEO 指纹实测定案）。
// 本开关在 ExecScript 入口脚本成功收尾后补一拍 idle 分发；默认开启，
// NOPUMP 负向对照用 C API 关掉，复现「泵缺失」的历史行为。
bool gIdlePumpEnabled = true;

// M2i：fatal 之后的「尸检探针」结果。脚本链失败时引擎还没析构，这时对 kag
// 做一次只读的类型探针，能直接回答「handlers 是不是忘了赋值 / 键是不是没建
// 出来」这类问题，而不是靠错误文案猜。空串表示没跑或没产出。
std::string gKagDiag;
// M3e 图像解码计数：MakeExecResult（本文件前段）要读，所以定义放在这里。
unsigned int gImagesDecoded = 0;
unsigned int gImageFailures = 0;
// M4k：pimg 观测面（进 JSON 的 makeExecResult 之外，另有 has() 判据口）
unsigned int gTextOps = 0;   // M4n：drawText op 总数（对白上屏的最硬指标）
// M4r：**单帧**排版统计。KAG 的消息层每行开头用全幅 fillRect 清屏，所以
// 一层里的 ops 就是「这一帧画面」。一拍能跑 8 个 beat，一整句 60 字可能在
// 一次 AdvanceTap 里就打完并被我清掉 —— 靠事后取快照永远看不到完整的一句。
// 所以要在 drawText 当场统计：这一帧最多摆了多少字、最多几行。
unsigned int gTextFrames = 0;      // M4y：消息层的换帧次数 = 真正播了几句
// M129：**本局最多有几笔字是「真的会画到屏幕上」的**。
// 和快照里的 textVisibleOps 不同，这一项不看最后一帧 —— KAG 收尾会
// `GalBoxVisual.clear()` 把整幅清空（层变不可见），事后取快照永远是 0，
// 于是「标题界面明明画出了开始游戏」也判成黑屏。峰值才是「这一局有没有
// 让玩家看见字」。
unsigned int gTextVisiblePeak = 0;
unsigned int gTextVisibleNow = 0;
// M129：最后一次真正写出来的台词。KAG 收尾会清屏（连 ops 一起清），事后
// 从场景图里再也拼不出那句话 —— 但「这一局播出过什么」是产品要的证据，
// 所以清屏前留一份快照。
std::string gLastTextCache;
// M129f：最后一句**剧情对白**（区别于 UI 文字）与累计句数。
std::string gLastDialogLine;
unsigned int gDialogLines = 0;
unsigned int gMaxFrameTextOps = 0;
unsigned int gMaxFrameTextRows = 0;
int gLastTextGid = -1;
// M30：对话历史。⚠️ 不能用 drawText 攒字：KAG 的消息层有打字机效果，一句会被
// 拆成好几次「清空 + 重画」，攒出来是「将臣「这」「个嘛……」两行。历史的数据源
// 改用**剧本行**：分段播放保证 cursor 之前的节点玩家都看过。       // M4o：最近一次写字的层（tap 后据此点亮消息层）
unsigned int gPimgNames = 0;
unsigned int gPimgBlocksSeen = 0;
unsigned int gPimgBlocksUsed = 0;
// M28：事件 CG 差分背景。`.scn` 里的 "ev302aa" 在 archive 里没有同名文件，
// 它是 evimage/ev302a.pimg 里的**命名块** "Aa"。以前这类背景整段是黑的。
unsigned int gBgPimgTries = 0;
unsigned int gBgPimgHits = 0;
std::string gLastBgPimg;
// M41：已读记录（按节点下标）。原版 Ctrl 只跳过读过的部分 —— 这条是
// 「快进不再替玩家吞新剧情」的唯一依据。只在本次会话内有效（不落盘）。
static std::vector<bool> gScnVisited;

std::string gLastImageError;
// M4y：剧情入口。`[sceneplay]` 把一份 .scn 交给 C++ 翻成 KAG 文本，
// 落成 __scn_play.ks 再由 KAG 自己执行；这几个是它的观测面。
int gScnPlayCount = 0;
int gScnPlayTexts = 0;
int gScnPlayScenes = 0;
std::string gScnPlayStorage;
std::string gScnPlayError;
std::string gScnLoadedStorage;   // M281：最近一次 loadScnProgress 读的是哪本
int gScnSprites = 0;
int gScnSpriteMissing = 0;   // M6：剧情立绘成功对上层表基名的数量
// M14：剧情分段进料。`kag.process` 是同步跑到底的，所以「点一下走一句」只能
// 靠宿主按句切片：解析一次 .scn 把节点缓存下来，每段只写一句到 __scn_seg.ks。
std::vector<galbox::KagNode> gScnNodes;
// M46：已读记录落盘。「下次打开还能快进跳过读过的」是 Ctrl 真正有用的
// 前提 —— 只在内存里记，关掉 App 就等于从没读过。
// 文件名按剧本 storage 的 djb2 低位分桶，区间压缩成 "a-b,c-d"。
static unsigned int ScnVisitedHash(const std::string &s) {
    unsigned int h = 5381u;
    for (unsigned char c : s) h = h * 33u + c;
    return h % 100000u;
}
static std::string ScnVisitedFile(const std::string &storage) {
    return "__scn_visited_" + std::to_string(ScnVisitedHash(storage)) + ".txt";
}
static std::string ScnVisitedPack() {
    std::string out;
    int i = 0;
    const int n = (int)gScnVisited.size();
    while (i < n) {
        if (!gScnVisited[i]) { ++i; continue; }
        int j = i;
        while (j + 1 < n && gScnVisited[j + 1]) ++j;
        if (!out.empty()) out.push_back(',');
        out += std::to_string(i) + "-" + std::to_string(j);
        i = j + 1;
    }
    return out;
}
static void ScnVisitedUnpack(const std::string &text) {
    if (gScnVisited.size() < gScnNodes.size())
        gScnVisited.resize(gScnNodes.size(), false);
    size_t p = 0;
    while (p < text.size()) {
        const size_t comma = text.find(',', p);
        const std::string seg = (comma == std::string::npos)
                                    ? text.substr(p) : text.substr(p, comma - p);
        const size_t dash = seg.find('-');
        if (dash != std::string::npos) {
            const int a = std::atoi(seg.substr(0, dash).c_str());
            const int b = std::atoi(seg.substr(dash + 1).c_str());
            for (int k = a; k <= b && k >= 0 && (size_t)k < gScnVisited.size(); ++k)
                gScnVisited[(size_t)k] = true;
        }
        if (comma == std::string::npos) break;
        p = comma + 1;
    }
}

size_t gScnCursor = 0;
long long gScnSegCount = 0;
long long gScnPlayTextLen = 0;
long long gScnSaves = 0;
long long gScnLoads = 0;
// M26：宿主侧预解析 `.ks` 里的 [select ...]。TJS 侧拿不到这些无名属性
// （elm.count=0、下标探测返回 void、TJS2 又没有 for-in），只能从原文切。
// M25：存档槽。槽 0 沿用老文件名（向后兼容），其余用 __scn_save<n>.txt。
static std::string ScnSlotFile(int slot) {
    if (slot <= 0) return "__scn_save.txt";
    return "__scn_save" + std::to_string(slot) + ".txt";
}
// M37：槽的「像人话」标签 —— 时间 + 存的那一刻在读哪一句。
// 光有「（已存档）」玩家分不清三个槽谁是谁。
static std::string ScnSlotMetaFile(int slot) {
    if (slot <= 0) return "__scn_meta.txt";
    return "__scn_meta" + std::to_string(slot) + ".txt";
}
// 没有真实时钟的宿主（同步泵）也走系统 time()：它至少是玩家手机的时间。
static std::string ScnNowStamp() {
    const std::time_t t = std::time(nullptr);
    std::tm tmv;
    std::tm *pt = nullptr;
#if defined(_WIN32)
    if (localtime_s(&tmv, &t) == 0) pt = &tmv;
#else
    pt = std::localtime(&t);
#endif
    if (!pt) return std::string("--");
    char buf[32];
    std::strftime(buf, sizeof(buf), "%m-%d %H:%M", pt);
    return std::string(buf);
}
long long gScnSlotSaves = 0;   // M25：非 0 槽的存档次数（诊断）
long long gScnSaveCursor = 0;
std::string gLastSlotMeta;            // M37：最近一次写 meta 的「时间|摘要」
// M42：屏幕上现在这张背景的 storage。存档时写进 meta，读档时再画回去 ——
// 否则读档后玩家盯着一块黑，直到剧本下一次 [bg]。
std::string gBgShown;
std::string gBgmShown;
std::string gFgShown;    // "storage|dress|face"（最近站上来的那张，诊断用）
// M48：三层各站着谁。存档要恢复的是**整屏**，不是最后一个人 —— 两人同屏
// 时只恢复一个，读档回来就少一半。
std::string gFgSlotShown[3];
std::string gRestoreBgName;
long long gTransReports = 0;   // M22：下发给平台的转场次数
int gBackdropGid = -1;                // M24：对话框底板层的 gid（一次性建立）
std::string gLastTextLayerSize = "";  // M24 诊断：最近落字层的 id 与尺寸
long long gWindowFills = 0;    // M24：给消息层补上的对话框底板条数
long long gScnSegEnds = 0;
long long gScnSegSilent = 0;   // M16：取了一段却一个字的 op 都没产出
long long gSegPrevOps = 0;
// M3l：首个失败原因（成功不清空）。首屏跑满后会出现 `LineBreak_a` 这类
// **非 PNG** 的换行标记图（KAG 内置字形），判据必须能分清「bg 解码失败」
// 和「非 PNG 占位」。
std::string gLastImageFailReason;

// M2e：脚本读取轨迹。只记「流已成功打开且正文已读到」的短名；
// execStorage 的存在性检查失败不会写进来，因此 trace 里出现 KAGLayer.tjs
// 就等于「文件真在包里、真被解码了」，而不是「碰巧名字对上了」。
std::string gScriptTrace;
unsigned gScriptsRead = 0;
// M252：以编译字节码（TJS2100）方式成功加载的脚本数。
unsigned gByteCodeScripts = 0;
// M2e-59：Storages.readText 调用次数（GalBox 扩展方法，给 TJS 侧 KAGParser
// 骨架读 scenario 全文用）。与 scriptsRead 分开：读文本不执行脚本。
unsigned gReadTextCalls = 0;

// M2e-2：GalBox 自写的 Layer 骨架（system/GalBoxLayer.tjs）加载状态。
// 取值："M2E2_LAYER_SKELETON"（已加载）/ "absent"（游戏包里没有这套骨架）/
//       "error: ..."（加载失败）。刻意**不**走 Scripts.execStorage ——
// 那会把 execStorageAttempts / scriptTrace / lastScriptError 全部污染，
// 让「官方脚本加载序列」这条判据失真（M2e-1 刚踩过 lastResolvedPath 的坑）。
std::string gShimStatus;

void ResetDiagnostics() {
    gSys = SystemState();
    // M2d：System.exePath 不再是空串，而是真实的游戏根目录（带尾部分隔符）。
    // 官方 Initialize.tjs 用它拼 autoPath（`System.exePath + "video/"`），
    // 也用它算二重起動锁的键值 —— 空串会让那句正则变成空操作的假验证。
    gSys.exePath = galbox::host::StorageRootPath();
    if (!gSys.exePath.empty() && gSys.exePath[gSys.exePath.size() - 1] != '/')
        gSys.exePath += '/';
    gDbg = DebugState();
    gFatalMessage.clear();
    gFatalBlock.clear();
    gFatalLine = -1;
    gFatalException.clear();
    gScriptTrace.clear();
    gKagDiag.clear();
    gScriptsRead = 0;
    gByteCodeScripts = 0;
    gReadTextCalls = 0;
    gShimStatus.clear();
}

// 引擎销毁前清掉「持有 TJS 对象引用」的字段（exceptionHandler 里存着脚本
// 函数对象），但保留计数与布尔观测值 —— 这样 Release 之后还能拼出完整诊断。
void ClearEngineScopedDiagnostics() {
    gSys.exceptionHandler.Clear();
}

void PushDebugLine(const std::string &line, bool notice) {
    // 自验开关：把脚本自己的 Debug.notice / System.inform 直接回显到 stderr。
    // 真运行排障时，这是唯一能看见「游戏脚本自己怎么说」的通道。
    if (std::getenv("GALBOX_DEBUG_ECHO"))
        std::fprintf(stderr, "[dbg] %s\n", line.c_str());
    if (notice) ++gDbg.noticeCalls;
    else ++gDbg.messageCalls;
    gDbg.last = line;
    gDbg.lines.push_back(line);
    if (gDbg.lines.size() > kDebugKeep) gDbg.lines.erase(gDbg.lines.begin());
}

// 必须在 catch 块内部调用（内部用 throw; 重新抛出当前异常来做分类）。
//
// 关键：**先捕获到局部变量，再按「不覆盖更具体信息」的原则提交**。
// 因为同一个失败会被捕获两次：execStorage 内部先抓到真正的异常，
// 之后原生方法返回 TJS_E_FAIL，TJS2 又把它转成一句笼统的
// "Unknown failure : FFFFFFFF" 抛给外层。若第二次无条件覆盖，
// 脚本名/行号会退化成调用点（run #26 实测 fatalBlock=startup.tjs:6，
// 真正抛错的 Initialize.tjs 行号被冲掉）。
void CaptureCurrentException() {
    std::string msg, block, exc;
    long long line = -1;
    try {
        throw;
    } catch (const TJS::eTJSScriptException &e) {
        msg = WideToUtf8(e.GetMessage().c_str());
        if (e.GetBlockName()) block = WideToUtf8(e.GetBlockName());
        line = static_cast<long long>(e.GetSourceLine());
        // throw new Exception("...") 的正文在异常对象的 message 属性里。
        tTJSVariant &val = const_cast<TJS::eTJSScriptException &>(e).GetValue();
        if (val.Type() == tvtObject) {
            iTJSDispatch2 *obj = val.AsObjectNoAddRef();
            if (obj) {
                tTJSVariant m;
                if (TJS_SUCCEEDED(obj->PropGet(0, TJS_W("message"), NULL, &m, obj)) &&
                    m.Type() == tvtString)
                    exc = WideToUtf8(ttstr(m).c_str());
            }
        }
    } catch (const TJS::eTJSScriptError &e) {
        msg = WideToUtf8(e.GetMessage().c_str());
        if (e.GetBlockName()) block = WideToUtf8(e.GetBlockName());
        line = static_cast<long long>(e.GetSourceLine());
    } catch (const TJS::eTJS &e) {
        msg = WideToUtf8(e.GetMessage().c_str());
    } catch (const TJS::eTJSSilent &) {
        msg = "silent exception unwind";
    } catch (...) {
        msg = "unknown C++ exception";
    }

    if (gFatalMessage.empty() && !msg.empty()) gFatalMessage = msg;
    if (gFatalBlock.empty() && !block.empty()) gFatalBlock = block;
    if (gFatalLine < 0 && line > 0) gFatalLine = line;
    if (gFatalException.empty() && !exc.empty()) gFatalException = exc;

    if (gFatalMessage.empty() && gFatalException.empty())
        gFatalMessage = "exception with empty message";
}

std::string MakeExecResult(bool ok, const char *reason, const char *entry,
                           const char *probe, long long probeValue,
                           unsigned readDelta, unsigned execCalls) {
    std::string s = "{\"ok\":";
    s += ok ? "true" : "false";
    s += ",\"entry\":\"" + JsonEscape(entry ? entry : "") + "\"";
    s += ",\"probe\":\"" + JsonEscape(probe ? probe : "") + "\"";
    s += ",\"probeValue\":" + std::to_string(probeValue);
    s += ",\"hostReadDelta\":" + std::to_string(readDelta);
    s += ",\"execStorageCalls\":" + std::to_string(execCalls);
    s += ",\"execStorageAttempts\":" + std::to_string(gExecStorageAttempts);
    s += ",\"byteCodeLoads\":" + std::to_string(gByteCodeLoads);
    // M2e-32：evalStorage 是否被注册 + 成功求值次数。负向对照关掉注册后
    // enabled=false；正常路径 enabled=true 且 calls>=1（存档文件存在时）。
    s += ",\"evalStorageEnabled\":"
       + std::string(gEvalStorageEnabled ? "true" : "false");
    s += ",\"evalStorageCalls\":" + std::to_string(gEvalStorageCalls);
    s += ",\"idlePumpEnabled\":"
       + std::string(gIdlePumpEnabled ? "true" : "false");
    s += ",\"build\":\"" + std::string(kBuildTag) + "\"";
    // 这三个固定标记都会被编进 app 二进制，CI 用 strings 逐个硬断言。
    // 历史标记不能因为升级而被替换掉 —— 否则「M2a/M2b 能力是否还在包里」
    // 就失去了可验证性（本轮差点把 M2A 标记覆盖成 M2C）。
    s += ",\"kag\":\"M2C_SYSTEM_DEBUG\"";
    s += ",\"storages\":\"M2B_STORAGES_AUTOPATH\"";
    s += ",\"scripts\":\"M2A_SCRIPTS_EXEC_STORAGE\"";
    // M2d：正则层换成 std::regex 重写版的固定标记
    s += ",\"regexp\":\"M2D_REGEXP_STDREGEX\"";
    // M2e：官方 KAG 系统脚本全量 vendoring 的固定标记（历史标记一律保留）
    s += ",\"kagSystem\":\"M2E_SYSTEM_SCRIPTS_VENDORED\"";
    // M2e-2：GalBox 的 Layer 骨架层（纯 TJS2 shim，替代官方 293KB 原生类）
    s += ",\"layerSkeleton\":\"M2E2_LAYER_SKELETON\"";
    // M2e-3：GalBox 的 Window 骨架层（同样纯 TJS2 shim）
    s += ",\"windowSkeleton\":\"M2E3_WINDOW_SKELETON\"";
    s += ",\"shim\":\"" + JsonEscape(gShimStatus.c_str()) + "\"";
    s += ",\"stage\":\"M2B_STORAGES_AUTOPATH\"";
    // 诊断必须能区分「真的按 autoPath 找到」与「碰巧被 basename 宽松回退命中」，
    // 也要能区分「Shift-JIS 正确解码」与「逐字节 latin-1 兜底但语法没报错」。
    s += ",\"autoPathCount\":" + std::to_string(galbox::host::AutoPathCount());
    s += ",\"autoPathHits\":" + std::to_string(galbox::host::AutoPathHitCount());
    s += ",\"shiftJisReads\":" + std::to_string(galbox::host::ShiftJisReadCount());
    s += ",\"lastEncoding\":\"" + JsonEscape(galbox::host::LastTextEncoding()) + "\"";
    s += ",\"lastResolvedPath\":\""
       + JsonEscape(galbox::host::LastResolvedPath().c_str()) + "\"";
    s += ",\"scriptTrace\":\"" + JsonEscape(gScriptTrace.c_str()) + "\"";
    s += ",\"scriptsRead\":" + std::to_string(gScriptsRead);
    s += ",\"readTextCalls\":" + std::to_string(gReadTextCalls);

    // ---- M2c：System / Debug 观测值 ----
    s += ",\"exePath\":\"" + JsonEscape(gSys.exePath.c_str()) + "\"";
    s += ",\"tickCalls\":" + std::to_string(gSys.tickCalls);
    s += ",\"informCalls\":" + std::to_string(gSys.informCalls);
    s += ",\"appLock\":" + std::string(gSys.appLockGranted ? "true" : "false");
    s += ",\"appLockKey\":\"" + JsonEscape(gSys.appLockKey.c_str()) + "\"";
    s += ",\"exitRequested\":" + std::string(gSys.exitRequested ? "true" : "false");
    s += ",\"continuousHandlers\":" + std::to_string(gSys.continuousHandlers);
    s += ",\"exceptionHandlerSet\":"
       + std::string(gSys.exceptionHandlerSet ? "true" : "false");
    s += ",\"debugMessages\":" + std::to_string(gDbg.messageCalls);
    s += ",\"debugNotices\":" + std::to_string(gDbg.noticeCalls);
    s += ",\"logAsErrorCalls\":" + std::to_string(gDbg.logAsErrorCalls);
    s += ",\"lastDebug\":\"" + JsonEscape(gDbg.last.c_str()) + "\"";
    // M2i：把 Debug.dm 的环形缓冲整段吐出来。KAG 的标签派发是「一拍一个标签」，
    // 只看最后一条 dm 会把前面若干拍（以及 tag 上下文、trace 行）全丢掉 ——
    // 排查 ch/l 这类「Member xxx does not exist」必须有整段序列。
    s += ",\"debugTail\":[";
    for (size_t i = 0; i < gDbg.lines.size(); ++i) {
        if (i) s += ",";
        s += "\"" + JsonEscape(gDbg.lines[i].c_str()) + "\"";
    }
    s += "]";
    s += ",\"lastInformMsg\":\"" + JsonEscape(gSys.lastInform.c_str()) + "\"";

    // ---- 异常定位：停在哪一句、什么原因 ----
    s += ",\"fatal\":\"" + JsonEscape(gFatalMessage.c_str()) + "\"";
    s += ",\"fatalBlock\":\"" + JsonEscape(gFatalBlock.c_str()) + "\"";
    s += ",\"fatalLine\":" + std::to_string(gFatalLine);
    s += ",\"fatalException\":\"" + JsonEscape(gFatalException.c_str()) + "\"";
    // 宿主侧（最内层）失败原因单独一个字段：脚本自己 try/catch 吞掉的失败
    // 不该被当成整体失败，但也不能让它消失在诊断里。
    s += ",\"lastScriptError\":\"" + JsonEscape(gLastScriptError.c_str()) + "\"";
    s += ",\"kagDiag\":\"" + JsonEscape(gKagDiag.c_str()) + "\"";
    // M4n：文字 op 计数 —— 对白是否真的走到 drawText（快照里能不能看见字）。
    s += ",\"textOps\":" + std::to_string(gTextOps);
    // M4r：单帧排版上限 —— 一帧最多摆几个字 / 几行（折行的硬证据）。
    s += ",\"frameTextOps\":" + std::to_string(gMaxFrameTextOps);
    // M129f：把「消息层上现在拼出来的那句话」直接放进快照。textOps 只能
    // 证明「画了几笔」，证明不了画的是剧本原文；判定「对白上屏」必须看原文。
    {
        // M129f：层上的字可能已经被后来的清屏抹掉（真包在剧本播完之后会
        // 进 UI 场景，那里 clearlayers），这时回落「最后一次真的画上去的
        // 那句话」，否则判据只能看到空串。
        std::string lt = GbRebuildLayerText(gLastTextGid);
        if (lt.empty()) lt = gLastTextCache;
        s += ",\"lastText\":\"" + JsonEscape(lt.c_str()) + "\"";
        s += ",\"lastDialog\":\"" + JsonEscape(gLastDialogLine.c_str()) + "\"";
        s += ",\"dialogLines\":" + std::to_string(gDialogLines);
    }
    s += ",\"frameTextRows\":" + std::to_string(gMaxFrameTextRows);
    s += ",\"pimgNames\":" + std::to_string(gPimgNames) +
         ",\"pimgBlocks\":" + std::to_string(gPimgBlocksSeen) +
         ",\"pimgUsed\":" + std::to_string(gPimgBlocksUsed) +
         ",\"bgPimgTries\":" + std::to_string(gBgPimgTries) +
         ",\"bgPimgHits\":" + std::to_string(gBgPimgHits) +
         ",\"lastBgPimg\":\"" + JsonEscape(gLastBgPimg.c_str()) + "\"" +
         ",\"imageDecoded\":" + std::to_string(gImagesDecoded) +
         ",\"imageFailures\":" + std::to_string(gImageFailures) +
         ",\"imageError\":\"" + JsonEscape(gLastImageError.c_str()) + "\"" +
         ",\"imageFailReason\":\"" + JsonEscape(gLastImageFailReason.c_str()) + "\"";


    s += ",\"error\":\"" + JsonEscape(reason ? reason : "") + "\"";
    s += "}";
    return s;
}

// ---- M2a：官方启动链的第一个原生类 Scripts -------------------------------
// kag3/template/startup.tjs 的唯一有效语句是
//     Scripts.execStorage("system/Initialize.tjs");
// 官方实现在 kirikiri2/src/core/base/ScriptMgnIntf.cpp（绑 tp_stub / Windows）。
// 这里给最小 iOS 实现：从宿主读脚本 → 交给同一个 tTJS 递归执行。
tTJS *gActiveEngine = nullptr;
// M3m：引擎保活。ExecScript 原先每次 new + Release —— 剧情跑完就整锅丢掉，
// 真机上「玩家点击 → 继续」根本无处可推。这里允许调用方显式要求保活，
// 之后由 GalBoxTJS2AdvanceTap() 在**同一个引擎**上推进一拍。
// 默认关：夹具要连跑 65 个场景，留 65 个引擎会把内存吃光。
tTJS *gRetainedEngine = nullptr;
bool gRetainEngineAfterExec = false;

static void ReleaseRetainedEngine() {
    if (!gRetainedEngine) return;
    if (gActiveEngine == gRetainedEngine) gActiveEngine = nullptr;
    try { gRetainedEngine->Release(); } catch (...) {}
    gRetainedEngine = nullptr;
}
// gLastScriptError 已上移到诊断状态区（MakeExecResult 要读它）。
unsigned gExecStorageCalls = 0;      // 成功执行完的次数（gExecStorageAttempts 见上方）

// M2e-32：`Scripts.evalStorage(fn)` 是官方读取「存档/系统变量数据」的原生
// 入口（MainWindow.tjs:1020/1032/1957/2130）：读一个 storage 的正文，当
// TJS 表达式求值后返回 Dictionary。与 execStorage 的区别是后者只执行脚本、
// 不返回值。缺了它，官方 loadSystemVariables() 会抛
// `Member "evalStorage" does not exist`，被 catch 包成
// `システム変数データを読み込めないか、あるいは...` @ MainWindow.tjs:1045。
//
// 负向对照的「变量唯一」铁律：不能靠删 TJS 文件（这是 C++ 原生方法），
// 因此用一个进程级开关 gEvalStorageEnabled（声明在本文件诊断状态区）在
// **注册时**决定是否挂载 evalStorage。关掉时方法真的不在 Scripts 类上，
// TJS 引擎会真抛 Member does not exist —— 与历史缺口一字不差。
// 默认 true（出包/app 侧永远带这个方法）。

// 测试专用开关：负向对照场景（独立进程）在 ExecScript 前调用它关掉方法注册。
// app 侧不调用，因此设备包里 evalStorage 恒在。
extern "C" void GalBoxTJS2SetEvalStorageEnabled(int enabled) {
    gEvalStorageEnabled = (enabled != 0);
}

// M2e-47 负向对照专用：关掉宿主空闲泵，复现「-5 后回し标签永远挂起」的
// 历史行为。默认开启；app 侧不要调用。
extern "C" void GalBoxTJS2SetIdlePumpEnabled(int enabled) {
    gIdlePumpEnabled = (enabled != 0);
}

// M106：EnumMembers 回调收集器：把成员名push进数组。
class GalBoxNameCollector : public tTJSNativeFunction {
    iTJSDispatch2 *Arr;
    tjs_int Idx;
public:
    GalBoxNameCollector(iTJSDispatch2 *arr)
        : tTJSNativeFunction(TJS_W("collect")), Arr(arr), Idx(0) { Arr->AddRef(); }
    ~GalBoxNameCollector() { Arr->Release(); }
    tjs_error TJS_INTF_METHOD Process(tTJSVariant *result, tjs_int numparams,
        tTJSVariant **param, iTJSDispatch2 *objthis)
    {
        if (result) result->Clear();
        return TJS_S_OK;
    }
    tjs_error TJS_INTF_METHOD FuncCall(tjs_uint32 flag, const tjs_char *membername,
        tjs_uint32 *hint, tTJSVariant *result, tjs_int numparams, tTJSVariant **param,
        iTJSDispatch2 *objthis)
    {
        if (numparams >= 1 && param[0]->Type() == tvtString && param[0]->GetString())
        {
            tTJSVariant item(param[0]->GetString());
            Arr->PropSetByNum(TJS_MEMBERENSURE, Idx++, &item, Arr);
        }
        if (result) *result = (tjs_int)1;
        return TJS_S_OK;
    }
};

// ---- M128：KAGEX 的 UI 容错层 ----------------------------------------------
//
// 「千恋＊万花」这类 KAGEX（新版 KAG）作品把界面交给 `system/UILoader.tjs`：
// 它从 `uipsd/*.psd`（PSD 源文件，靠 psd.dll 解析）里按标签切层，结果塞进
// `uiload()` 返回对象的 `names` 字典，之后 `sysscn/quickmenu.tjs` 拿
// `uibase.names[tag]` 建快捷菜单按钮。我们没有 PSD 解析，`names` 是空的，
// 于是 quickmenu 的构造器直接
//
//     EventProxyLayer: レイヤ customがありません
//
// 抛出，`sysscn/react.tjs` 整条启动链被打死 —— 剧本一句都还没读。
//
// 取舍：给 `names` 装一个「取不到就现造一个不可见空层」的 call-missing。
// 快捷菜单的按钮会被照常建出来（看不见、点不到），启动链能继续走到剧本。
// 这不是长久的做法 —— 真 UI 要等 PSD 层（uibase/UILoader）实现，届时游戏
// 自己会把 names 填满，这个兜底自然用不上。
//
// 为什么挂在「UILoader.tjs 执行完之后」：`uiload` 是它定义的全局函数，
// 定义之前包装没有意义；而调用方（react.tjs）在这之后才跑。
// KAGEX 的 UI 归档是 **`global.uibase`**，不是 window 上的成员。
//
// 这条是 M128 走了三个弯才实测出来的：`GALBOX_UI_DBG=1` 打印的
// `typeof global.uibase => Object` 说明 UILoader.tjs 跑完就把 uibase 挂到了
// 全局，而我们之前在 Window/Layer 构造里塞的 names 完全没人看 —— 所以
// 「自带 uibase」和「包装 uiload」两条路都没生效（前者反而把 MessageLayer
// 带进 Invalid object context）。
//
// 正确做法：等 UILoader 建完 `global.uibase` 之后，**改它的 names**。
// 时机不好抓（uiload 是命名空间对象、从不被调用），所以挂在每次
// execStorage 的入口：只要发现 `global.uibase.names.custom` 还取不到，
// 就用 GalBoxWindow.tjs 里的 __gbMakeUiBase 换一份「每个 tag 都是真 Layer」的
// names 上去。真正被游戏脚本创建的具名层之后会覆写同名 tag（Layer 的
// _syncVisual 会写 window.names），两者不冲突。
// M200：给 uiloadParse 套「可选 UI 兜底」。
// 真包曲名指示器（bgmtitle）是 csv+png 的 extra 类型 UI，我们这套桩里解析
// 不出来，原函数返回 void ⇒ bgmtitleindicator.tjs 的 `with (ui[base])` 抛
// `Cannot convert ((string)"bgmtitle" to Object)`，把 react.tjs →
// callAfterInit 这条 after-init 注册链整段打断（标题页因此一个菜单按钮都不出）。
// 只对 storage=="bgmtitle" 返回空白占位元素，其它完全不碰。
// M241：`uiloadGetRect` 的**空矩形兜底**。
//
// 真包 main/yuzu_touchui.tjs:62-80 是「快捷条」初始化：
//     arrowRect = uiloadGetRect("base.arrow", ui);
//     with (arrowRect) { .ox += .w; .oy += .h/2; ... }
// uiloadParse 出来的 ui 里没有 base.arrow 这一项时它返回 void，`with(void)`
// 立刻抛 `Cannot convert the variable type ((void) to Object)`。
//
// 这一抛发生在 global.callAfterInit() 的**第 N 条回调**里。callAfterInit
// 是「逐条调用 afterInitCallback」的普通循环，没有 try/catch —— 于是它后面
// 的几十条回调（标题菜单、按钮、UI 页切换）全部不再执行，标题页永远只有
// 背景 + logo。自验实测：93 条回调只跑到 touchui 那条就整链中止。
//
// 这里只做一件事：uiloadGetRect 返回 void 时给一个全 0 的矩形，让上层
// `with()` 能继续，把 callAfterInit 链条走完。几何是 0 不致命（该元素本来
// 就不存在），但链路不能再断。
static void MaybeWrapUiloadGetRect() {
    static bool applied = false;
    if (applied || !gActiveEngine) return;
    if (std::getenv("GALBOX_NO_UIGR_WRAP")) { applied = true; return; }
    try {
        tTJSVariant tv;
        gActiveEngine->EvalExpression(TJS_W("typeof global.uiloadGetRect"), &tv,
            NULL, TJS_W("GbProbeUGR"), 0);
        const bool has = tv.Type() == tvtString && tv.GetString() &&
            !TJS_strcmp(tv.GetString(), TJS_W("Object"));
        if (!has) return;
        gActiveEngine->ExecScript(
            TJS_W(
            "{"
            "  global.__gbUGR = 1;"
            "  var __gbUGRo = global.uiloadGetRect;"
            "  global.uiloadGetRect = function(nm, ui) {"
            "    var r = void;"
            "    try { r = __gbUGRo(nm, ui); } catch(e) { r = void; }"
            "    if(r === void) r = %[ ox:0, oy:0, w:0, h:0,"
            "                          x:0, y:0, left:0, top:0,"
            "                          width:0, height:0 ];"
            "    return r;"
            "  };"
            "}"
            ),
            NULL, gActiveEngine->GetGlobalNoAddRef(), TJS_W("GalBoxUGRWrap"), 0);
        applied = true;
        std::fprintf(stderr, "[uigr-wrap] installed\n");
    } catch (const eTJSError &e) {
        ttstr gm = e.GetMessage();
        std::fprintf(stderr, "[uigr-wrap] failed: %ls\n", (const wchar_t*)gm.c_str());
    } catch (...) {
        std::fprintf(stderr, "[uigr-wrap] failed (unknown)\n");
    }
}

static void MaybeWrapUiloadParse() {
    MaybeWrapUiloadGetRect();
    static bool applied = false;
    if (applied || !gActiveEngine) return;
    // M208：自验开关——关掉这层包装，看游戏自己的 uiloadParse 到底报什么错。
    if (std::getenv("GALBOX_NO_UILOAD_WRAP")) { applied = true; return; }
    // 注意：UILoader.tjs 是**执行前**就会走到这里，那时 uiloadParse 还不存在。
    // 所以「查不到就不算装过」，等下一次（load 完 / react.tjs 之前）再来。
    try {
        tTJSVariant tv;
        gActiveEngine->EvalExpression(TJS_W("typeof global.uiloadParse"), &tv,
            NULL, TJS_W("GbProbeUP"), 0);
        const bool has = tv.Type() == tvtString && tv.GetString() &&
            !TJS_strcmp(tv.GetString(), TJS_W("Object"));
        if (!has) return;
        gActiveEngine->ExecScript(
            TJS_W(
            "{"
            "  global.__gbUpWrap = 1;"
            "  var __gbUpOrig = global.uiloadParse;"
            "  global.__gbDummyUi = function(){"
            "    return %[ result: %[ base: %[x:0,y:0,width:0,height:0],"
            "                              text: %[x:0,y:0,width:0,height:0],"
            "                              bgmtitle: %[x:0,y:0,width:0,height:0] ],"
            "                 names: %[], evals: %[], order: %[], check: %[] ];"
            "  };"
            "  global.uiloadParse = function(elm){"
            "    var r = void;"
            "    try { r = __gbUpOrig(elm); } catch(e) { r = void; }"
            "    if(r !== void && r.result !== void) return r;"
            "    if(elm !== void && elm.storage == \"bgmtitle\") return global.__gbDummyUi();"
            "    return r;"
            "  };"
            "}"
            ),
            NULL, gActiveEngine->GetGlobalNoAddRef(), TJS_W("GalBoxUiloadWrap"), 0);
        applied = true;
        std::fprintf(stderr, "[uiload-wrap] installed\n");
    } catch (const eTJSError &e) {
        ttstr gm = e.GetMessage();
        std::fprintf(stderr, "[uiload-wrap] install failed: %ls\n", (const wchar_t*)gm.c_str());
    } catch (...) {
        std::fprintf(stderr, "[uiload-wrap] install failed (unknown)\n");
    }
}

// M210：把游戏自己的 UI 总装脚本 UILoader.tjs 提前跑起来。
//
// 真包 sysscn/react.tjs 里会 KAGLoadScript("UILoader.tjs")，但 react 的
// 前半段（BgmTitleIndicator 等组件）会先抛错，导致 UILoader 根本没机会
// 加载 —— 于是 global.uiloadParse 永远是 undefined，整条 UI 链（title
// 菜单、按钮、快捷菜单）全部落空，我们只能用替身层顶着。
// 这里在 react.tjs 执行**之前**用游戏自己的 KAGLoadScript 补一刀。
static void MaybePreloadUILoader(const std::string &why) {
    if (!gActiveEngine) return;
    if (std::getenv("GALBOX_NO_PRELOAD_UILOADER")) return;
    static int tries = 0;
    if (tries >= 3) return;
    ++tries;
    try {
        tTJSVariant tv;
        gActiveEngine->EvalExpression(TJS_W("typeof global.uiloadParse"), &tv,
            NULL, TJS_W("GbPreloadUL"), 0);
        const bool has = tv.Type() == tvtString && tv.GetString() &&
            !TJS_strcmp(tv.GetString(), TJS_W("Object"));
        if (has) return;
    } catch (...) { return; }
    try {
        gActiveEngine->ExecScript(
            TJS_W("try { KAGLoadScript(\"UILoader.tjs\"); } catch(e) {"
                  "  global.__gbUlErr = \"\" + e.message; }"),
            NULL, NULL, TJS_W("GbPreloadUL"), 0);
        tTJSVariant tv2;
        gActiveEngine->EvalExpression(TJS_W("typeof global.uiloadParse"), &tv2,
            NULL, TJS_W("GbPreloadUL"), 0);
        std::fprintf(stderr, "[preload-ul] why=%s typeof=%ls\n", why.c_str(),
            tv2.Type() == tvtString && tv2.GetString() ? (const wchar_t*)tv2.GetString() : L"?");
    } catch (...) {
        std::fprintf(stderr, "[preload-ul] threw at %s\n", why.c_str());
    }
}

static void MaybePatchUiBase() {
    static bool applied = false;
    // M195：包里真有 uipsd/*.pimg 时，游戏自己的 UILoader 会建出真 names。
    // 这时再盖一层「不可见空层」替身反而把真 UI 顶掉。自验用开关关掉它。
    if (std::getenv("GALBOX_NO_UI_PATCH")) { applied = true; return; }
    if (applied || !gActiveEngine) return;
    static const char *kPatch =
        "global.__gbUiTryPatch = function () {\n"
        "  var ub = void;\n"
        "  try { ub = global.uibase; } catch (e) { ub = void; }\n"
        "  if (ub === void || ub === null) return 0;\n"
        "  var ns = void;\n"
        "  try { ns = ub.names; } catch (e) { ns = void; }\n"
        "  if (ns !== void && ns !== null) {\n"
        "    var probe = void;\n"
        "    try { probe = ns[\"custom\"]; } catch (e) { probe = void; }\n"
        "    if (probe !== void && probe !== null) return 1;\n"
        "  }\n"
        "  if (global.__gbMakeUiBase === void) return 0;\n"
        "  var win = void;\n"
        "  try { win = global.window; } catch (e) { win = void; }\n"
        "  if (win === void) { try { win = kag.window; } catch (e) { win = void; } }\n"
        "  var ui = void;\n"
        "  try { ui = global.__gbMakeUiBase(win); } catch (e) { return 0; }\n"
        "  try { ub.names = ui.names; } catch (e) { return 0; }\n"
        "  return 1;\n"
        "};\n";
    try {
        ttstr code(kPatch);
        gActiveEngine->ExecScript(code.c_str(), NULL, NULL, TJS_W("GalBoxUiBasePatch"), 0);
        tTJSVariant r;
        gActiveEngine->EvalExpression(TJS_W("global.__gbUiTryPatch()"), &r);
        if ((int)r != 0) {
            applied = true;
            std::fprintf(stderr, "[uibase] patched global.uibase.names\n");
        }
    } catch (...) {
        std::fprintf(stderr, "[uibase] patch threw\n");
    }
}

class tTJSNC_Scripts : public tTJSNativeClass {
public:
    tTJSNC_Scripts() : tTJSNativeClass(TJS_W("Scripts")) {
        TJS_BEGIN_NATIVE_MEMBERS(Scripts)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        // M106：真包 Utils.tjs 的 copyTag() 用 Scripts.getObjectKeys(obj)
        // 取对象的成员名数组（Kirikiri 某些衍生版的原生扩展）。
        TJS_BEGIN_NATIVE_METHOD_DECL(getObjectKeys)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            // 数组一律走工厂：它负责挂 tTJSArrayNI。直接 new 出来的对象
            // NativeInstance 为空，GC Finalize 时会抛
            // "Invalid object context"（TJS_E_NATIVECLASSCRASH）。
            iTJSDispatch2 *arr = TJSCreateArrayObject();
            tTJSVariantClosure obj = param[0]->AsObjectClosure();
            if (obj.Object)
            {
                GalBoxNameCollector cb(arr);
                tTJSVariantClosure cbclo(&cb, NULL);
                obj.Object->EnumMembers(0, &cbclo, obj.ObjThis);
            }
            obj.Release();
            if (result) *result = tTJSVariant(arr, arr);
            arr->Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getObjectKeys)

        // M118：真包 Conductor/execCommand 会调 `Scripts.clone(tagObj)` 做
        // 标签对象的浅拷贝（原版 Kirikiri 里没有这个方法，是该游戏的脚本
        // 在 Scripts 类对象上挂的扩展；我们没跑那段扩展，于是这里补一个
        // 等价的原生实现：把源对象的可枚举成员逐个 PropSet 到新对象）。
        TJS_BEGIN_NATIVE_METHOD_DECL(clone)
        {
            if (result) result->Clear();
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            if (param[0]->Type() != tvtObject) {
                if (result) *result = *param[0];   // 非对象原样返回，不抛转换错误
                return TJS_S_OK;
            }
            tTJSVariantClosure src = param[0]->AsObjectClosure();
            if (!src.Object) { src.Release(); return TJS_S_OK; }
            // M196：用 Dictionary 而非 CustomObject —— loadPIMG 会读
            // `clone.same_image` 判「是否复用同图」，Dictionary 对缺失成员
            // 返回 void（CustomObject 会抛 Member does not exist），cdeq
            // void==void 得 true 才走 layer_id 分支。
            iTJSDispatch2 *dst = TJSCreateDictionaryObject();
            iTJSDispatch2 *names = TJSCreateArrayObject();
            {
                GalBoxNameCollector cb(names);
                tTJSVariantClosure cbclo(&cb, NULL);
                src.Object->EnumMembers(0, &cbclo, src.ObjThis);
            }
            tjs_int n = 0;
            {
                tTJSVariant cnt;
                names->PropGet(0, TJS_W("count"), NULL, &cnt, names);
                n = (tjs_int)cnt;
            }
            for (tjs_int i = 0; i < n; i++) {
                tTJSVariant nm;
                names->PropGetByNum(0, i, &nm, names);
                if (nm.Type() != tvtString || !nm.GetString()) continue;
                tTJSVariant v;
                if (TJS_SUCCEEDED(src.Object->PropGet(0, nm.GetString(), NULL, &v, src.ObjThis))) {
                    dst->PropSet(TJS_MEMBERENSURE, nm.GetString(), NULL, &v, dst);
                }
            }
            names->Release();
            if (result) *result = tTJSVariant(dst, dst);
            dst->Release();
            src.Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(clone)


        TJS_BEGIN_NATIVE_METHOD_DECL(execStorage)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            ttstr mode;
            if (numparams >= 2 && param[1]->Type() != tvtVoid)
                mode = *param[1];

            // 宿主读流工厂对缺失文件返回「空流」（官方 Array.load 不做空指针
            // 检查）。execStorage 若不先判存在，缺失的 .tjs 会被当成空脚本
            // 静默执行，把加载失败伪装成成功。
            std::string nameU8 = WideToUtf8(name.c_str());
            if (!galbox::host::IsExistentStorage(nameU8)) {
                gLastScriptError = "Storages: script not found via autoPath: " + nameU8;
                { std::fprintf(stderr, "[execStorage] fail name=%s reason=%s\n", nameU8.c_str(), gLastScriptError.c_str()); return TJS_E_FAIL; }
            }
            // 尝试与成功要分开计数：内层脚本抛异常时 execStorage 会返回
            // TJS_E_FAIL，execStorageCalls 不加 —— 若只有这一个计数，
            // 「调用了但内层失败」和「根本没调用」就分不开（run #24 踩过）。
            ++gExecStorageAttempts;
            // M200：react.tjs 里会跑到 bgmtitle 的 uiloadParse —— 先装兜底。
            if (nameU8.find("react.tjs") != std::string::npos)
                MaybePreloadUILoader(nameU8);
            if (nameU8.find("react.tjs") != std::string::npos ||
                nameU8.find("UILoader.tjs") != std::string::npos)
                MaybeWrapUiloadParse();
            // 入口也试一次：UILoader 建好 uibase 之后的下一次脚本加载就能用上
            // 替身 names（成功路径里那次是补漏）。
            MaybePatchUiBase();

            // M252：真包 system/*.tjs 绝大多数是 **TJS2 编译字节码**（文件头
            // "TJS2100\\0"）。此前这里一律当文本来读再 ExecScript，于是 142 次
            // KAGLoadScript 全部 "Syntax error"/"Invalid character '\\x01'"，
            // 整个 UI 层系统（KAGLayer/ButtonLayer/MessageLayer/uiload 页）都没
            // 能被加载 —— 这才是标题页「层建出来、一张图没有、picturedLayers=0」
            // 的总根因，不是图片加载器的问题。
            // 先按二进制嗅探文件头，命中就交给 tTJS::LoadByteCode。
            if (gActiveEngine) {
                tTJSBinaryStream *bs = TJS::TJSCreateBinaryStreamForRead(name, ttstr());
                if (bs) {
                    bool isBc = false;
                    try {
                        tjs_uint64 blen = bs->GetSize();
                        if (blen >= 8) {
                            tjs_uint8 hdr[8] = {0,0,0,0,0,0,0,0};
                            bs->Read(hdr, 8);
                            isBc = (hdr[0]=='T' && hdr[1]=='J' && hdr[2]=='S' && hdr[3]=='2' &&
                                    hdr[4]=='1' && hdr[5]=='0' && hdr[6]=='0' && hdr[7]==0);
                        }
                    } catch (...) { isBc = false; }
                    if (isBc) {
                        try {
                            bs->Seek(0, TJS_BS_SEEK_SET);
                            gActiveEngine->LoadByteCode(bs, result, NULL, name.c_str());
                            ++gExecStorageCalls;
                            if (!gScriptTrace.empty()) gScriptTrace += ",";
                            gScriptTrace += nameU8;
                            ++gScriptsRead;
                            gByteCodeScripts++;
                            // M295：嗅探路径以前只加 gByteCodeScripts（没人读的计数器），
                            // 于是「字节码真跑了」在快照里仍是 byteCodeLoads=0 ——
                            // BC / BCCHAIN / BCENTRY 三条 M2h 就是这么被误判成红的。
                            // 两条路径（嗅探命中 / 编译失败后回退）都算一次字节码加载。
                            ++gByteCodeLoads;
                            if (std::getenv("GALBOX_TRACE_EXEC"))
                                std::fprintf(stderr, "[exec-bc] %s\n", nameU8.c_str());
                            delete bs;
                            return TJS_S_OK;
                        } catch (const TJS::eTJSScriptException &e) {
                            gLastScriptError = "bytecode: " + WideToUtf8(e.GetMessage().c_str());
                            CaptureCurrentException();
                        } catch (const TJS::eTJSScriptError &e) {
                            gLastScriptError = "bytecode: " + WideToUtf8(e.GetMessage().c_str());
                            CaptureCurrentException();
                        } catch (...) {
                            gLastScriptError = "bytecode load failed for " + nameU8;
                            CaptureCurrentException();
                        }
                    }
                    delete bs;
                }
            }

            iTJSTextReadStream *stream = TJSCreateTextStreamForRead(name, mode);
            if (!stream) {
                gLastScriptError = "stream factory returned NULL for " +
                                   WideToUtf8(name.c_str());
                { std::fprintf(stderr, "[execStorage] fail name=%s reason=%s\n", nameU8.c_str(), gLastScriptError.c_str()); return TJS_E_FAIL; }
            }
            tTJSString body;
            try {
                stream->Read(body, 0);
                stream->Destruct();
            } catch (...) {
                try { stream->Destruct(); } catch (...) {}
                gLastScriptError = "host read failed for " + WideToUtf8(name.c_str());
                { std::fprintf(stderr, "[execStorage] fail name=%s reason=%s\n", nameU8.c_str(), gLastScriptError.c_str()); return TJS_E_FAIL; }
            }
            if (!gActiveEngine) {
                gLastScriptError = "no active TJS2 engine";
                { std::fprintf(stderr, "[execStorage] fail name=%s reason=%s\n", nameU8.c_str(), gLastScriptError.c_str()); return TJS_E_FAIL; }
            }
            if (std::getenv("GALBOX_BC_DBG"))
                std::fprintf(stderr, "[exec] %s engine=%p global=%p\n",
                             nameU8.c_str(), (void*)gActiveEngine,
                             (void*)gActiveEngine->GetGlobalNoAddRef());

            // 到这里文件已确实存在、流已打开、正文已读入（含 CP932 解码）。
            // 此后 ExecScript 抛异常属于「脚本内容的问题」，不再是「缺文件」。
            if (!gScriptTrace.empty()) gScriptTrace += ",";
            gScriptTrace += nameU8;
            ++gScriptsRead;
            if (std::getenv("GALBOX_TRACE_EXEC"))
                std::fprintf(stderr, "[exec] %s\n", nameU8.c_str());
            try {
                gActiveEngine->ExecScript(body.c_str(), result, NULL,
                                          name.c_str(), 0);
                ++gExecStorageCalls;
                if (nameU8.find("UILoader.tjs") != std::string::npos)
                    MaybeWrapUiloadParse();
                if (std::getenv("GALBOX_UP_TRACE")) {
                    try {
                        tTJSVariant tv;
                        gActiveEngine->EvalExpression(TJS_W("typeof global.uiloadParse"),
                            &tv, NULL, name.c_str(), 0);
                        std::fprintf(stderr, "[up] %-40s typeof=%ls\n", nameU8.c_str(),
                            tv.Type() == tvtString && tv.GetString() ? (const wchar_t*)tv.GetString() : L"?");
                    } catch (...) {}
                }
                // M79 诊断：定位是哪一个脚本把 vendor 全局开关弄丢的。
                if (std::getenv("GALBOX_BC_DBG")) {
                    try {
                        tTJSVariant chk;
                        gActiveEngine->EvalExpression(
                            TJS_W("typeof global.selectFontDoUserSelect"), &chk,
                            NULL, name.c_str(), 0);
                        std::fprintf(stderr, "[compat] after %s typeof=%ls\n",
                                     nameU8.c_str(),
                                     (const wchar_t*)chk.GetString());
                        tTJSVariant kw;
                        gActiveEngine->EvalExpression(
                            TJS_W("typeof global.KAGWindow"), &kw,
                            NULL, name.c_str(), 0);
                        tTJSVariant kwv;
                        const tjs_char *kwt = TJS_W("?");
                        try {
                            gActiveEngine->EvalExpression(
                                TJS_W("global.KAGWindow"), &kwv,
                                NULL, name.c_str(), 0);
                        } catch (...) {}
                        std::fprintf(stderr,
                                     "[compat] after %s KAGWindow typeof=%ls type=%d\n",
                                     nameU8.c_str(),
                                     (const wchar_t*)kw.GetString(),
                                     (int)kwv.Type());
                    } catch (...) {
                        std::fprintf(stderr, "[compat] after %s <check threw>\n",
                                     nameU8.c_str());
                    }
                }
            } catch (...) {
                // 内层脚本抛的异常必须在这里就把「哪一句、什么正文」记下来。
                // 只写一句 "exception in execStorage(xxx)" 会把 TJS 的真实错误
                // （脚本名/行号/Exception 正文）永久丢掉 —— Initialize.tjs 的
                // 失败点正是靠这些字段才能定位。
                CaptureCurrentException();

                // M71：TJS2100 字节码。
                // 真包里 220 个 .tjs 有 193 个是编译过的字节码（文件头
                // "TJS2100\0"），当源码编译必然是一句 Syntax error。
                //
                // 为什么放在**失败之后**才试：提前开流嗅探会让 hostReadDelta
                // 加一，而 M2a 那批老用例全是按读取次数断言的 —— 试过一次就
                // 把 M2a 打红了。这里只有真编译失败（也就是字节码文件）才会
                // 多读一次，正常脚本的计数一点不变。
                {
                    tTJSBinaryStream *bs =
                        TJS::TJSCreateBinaryStreamForRead(name, ttstr());
                    if (bs) {
                        bool isByteCode = false;
                        try {
                            isByteCode = gActiveEngine->LoadByteCode(
                                bs, result, NULL, name.c_str());
                        } catch (...) {
                            isByteCode = false;
                            // 诊断：字节码是「加载成功但执行期抛异常」，还是
                            // 压根加载失败？异常类型与正文打印出来，否则外层
                            // 只剩一句 "Unknown failure : FFFFFFFF"。
                            if (std::getenv("GALBOX_BC_DBG")) {
                                try { throw; }
                                catch (const TJS::eTJSScriptException &ex) {
                                    std::fprintf(stderr,
                                        "[bc] exec %s -> scriptException: %s @ %s:%lld\n",
                                        WideToUtf8(name.c_str()).c_str(),
                                        WideToUtf8(ex.GetMessage().c_str()).c_str(),
                                        ex.GetBlockName() ? WideToUtf8(ex.GetBlockName()).c_str() : "?",
                                        (long long)ex.GetSourceLine());
                                } catch (const TJS::eTJS &ex) {
                                    std::fprintf(stderr, "[bc] exec %s -> eTJS: %s\n",
                                        WideToUtf8(name.c_str()).c_str(),
                                        WideToUtf8(ex.GetMessage().c_str()).c_str());
                                } catch (const std::exception &ex) {
                                    std::fprintf(stderr, "[bc] exec %s -> std: %s\n",
                                        WideToUtf8(name.c_str()).c_str(), ex.what());
                                } catch (...) {
                                    std::fprintf(stderr, "[bc] exec %s -> unknown\n",
                                        WideToUtf8(name.c_str()).c_str());
                                }
                            }
                            // 先清掉上一次（源码编译失败）留下的诊断，否则
                            // CaptureCurrentException 会因为「不覆盖已有的」
                            // 把真正的字节码错误藏起来。
                            gFatalMessage.clear();
                            gFatalBlock.clear();
                            gFatalLine = -1;
                            gFatalException.clear();
                            CaptureCurrentException();
                        }
                        // tTJSBinaryStream 是虚析构，没有文本流那套 Destruct()。
                        try { delete bs; } catch (...) {}
                        if (isByteCode) {
                            ++gExecStorageCalls;
                            ++gByteCodeLoads;
                            // 刚才那次源码编译失败留下的诊断要清掉，
                            // 否则一个「其实跑成功了」的字节码脚本会在快照里
                            // 顶着 fatal=Syntax error。
                            gFatalMessage.clear();
                            gFatalBlock.clear();
                            gFatalLine = -1;
                            gFatalException.clear();
                            gLastScriptError.clear();
                            // KAGEX 的 UI 链：UILoader.tjs 建完 global.uibase 之后，
                            // 就把它的 names 换成一组「存在但不可见」的层。
                            MaybePatchUiBase();
                            if (std::string(WideToUtf8(name.c_str())).find("UILoader.tjs") !=
                                std::string::npos)
                                MaybeWrapUiloadParse();
                            return TJS_S_OK;
                        }
                    }
                }

                // 同样按「不覆盖更具体信息」处理：最内层（真正的根因）先写，
                // 外层 execStorage 只补空。否则 upstream 一层层回卷时，
                // 「哪个文件没找到」会被覆盖成一句 "exception in execStorage(...)"。
                std::fprintf(stderr,
                             "[execStorage] caught %s -> msg=%s block=%s line=%lld exc=%s\n",
                             WideToUtf8(name.c_str()).c_str(),
                             gFatalMessage.c_str(), gFatalBlock.c_str(),
                             (long long)gFatalLine, gFatalException.c_str());
                // M128：「UI 层缺失」不该杀死整个游戏。
                //
                // KAGEX 的启动链是 boot → Initialize → AfterInit → react.tjs，
                // 后面每一层都是 `execStorage(下一层)`。react.tjs 里会先把快捷
                // 菜单、存档 UI、CG 鉴赏这些 KAGEX 组件建起来，其中任何一句
                // `EventProxyLayer: レイヤ xxxがありません`（UI 层来自 uipsd 的
                // PSD，我们没有解析器）都会冒到最外层，于是**连剧本都读不到**
                // 就弹「致命的なエラー」。
                //
                // 产品判断：这些是**可选 UI**，缺了不影响「看得见 / 有声音 /
                // 点得动」的核心体验。所以对「UI 层缺失」这一类错误降级处理：
                // 记一条 notice，把 execStorage 当成功返回，让启动链继续。
                // 其他任何脚本错误仍然原样往上抛（不能掩盖真正的 bug）。
                // 想要严格模式（排查用）设 GALBOX_STRICT_UI=1。
                {
                    bool uiOnly = gFatalMessage.find("レイヤ ") != std::string::npos &&
                                  gFatalMessage.find("がありません") != std::string::npos;
                    // KAGEX 的 UI 总装脚本（sysscn/react.tjs）整体算「可选 UI」。
                    // 它里面是快捷菜单/存档界面/CG 鉴赏的搭建，桩件缺一个就会
                    // 抛各种不同类型的错（缺层、缺成员、(void) to Object...），
                    // 逐个 match 既追不完也脆弱。产品判断：这一层失败不该挡住
                    // 「读剧本、出字、出声」，所以整体降级；严格模式仍可开。
                    std::string nm8 = WideToUtf8(name.c_str());
                    if (!uiOnly && nm8.find("react.tjs") != std::string::npos)
                        uiOnly = true;
                    if (uiOnly && !std::getenv("GALBOX_STRICT_UI")) {
                        static int uiDegraded = 0;
                        ++uiDegraded;
                        std::fprintf(stderr,
                            "[execStorage] ui-degraded(%d) %s -> %s（UI 层缺失，按可选处理，继续）\n",
                            uiDegraded, WideToUtf8(name.c_str()).c_str(),
                            gFatalMessage.c_str());
                        gFatalMessage.clear();
                        gFatalBlock.clear();
                        gFatalLine = -1;
                        gFatalException.clear();
                        gLastScriptError.clear();
                        // M199：react.tjs 的**最后一句**就是 global.callAfterInit()。
                        // 它把 afterInitCallback 里登记的几十个标签处理器/回调
                        //（syspage、quickmenu、Dialog 的那些）真正装到 kag 上。
                        // 这一层按「可选 UI」降级后如果不补跑，后面整局都缺这些
                        // 处理器 —— 标题页因此只剩背景图，一个菜单按钮都不出。
                        // 所以降级放行时把 callAfterInit 补调一次（仅此一次）。
                        if (nm8.find("react.tjs") != std::string::npos && gActiveEngine) {
                            static bool afterInitDone = false;
                            if (!afterInitDone) {
                                afterInitDone = true;
                                try {
                                    tTJSVariant v;
                                    gActiveEngine->EvalExpression(
                                        TJS_W("(function(){ if(typeof global.callAfterInit!=\"Object\") return \"no-cai\"; try{ global.callAfterInit(); return \"ok\"; }catch(e){ return \"err:\"+e.message; } })()"),
                                        &v, NULL, TJS_W("GalBoxAfterInit"), 0);
                                    std::fprintf(stderr, "[after-init] callAfterInit -> %ls\n",
                                        v.Type() == tvtString && v.GetString() ? (const wchar_t*)v.GetString() : L"?");
                                } catch (...) {
                                    std::fprintf(stderr, "[after-init] callAfterInit threw\n");
                                }
                            }
                        }
                        return TJS_S_OK;
                    }
                }
                if (gLastScriptError.empty())
                    gLastScriptError = "exception in execStorage(" +
                                       WideToUtf8(name.c_str()) + ")";
                // M128 诊断：KAGEX 的 UI 层到底挂在哪个对象上、里面有没有 tag。
                if (std::getenv("GALBOX_UI_DBG") && gActiveEngine) {
                    static const char *kProbe[] = {
                        "typeof global.window",
                        "typeof uibase",
                        "typeof window",
                        "typeof global.uibase",
                        "typeof window.uibase",
                        "typeof kag.window.uibase",
                        "typeof uiload",
                        "typeof uiloadSystem",
                        "typeof global.__gbUiErr",
                        "global.__gbUiErr",
                        "typeof global.__gbMakeUiBase",
                        "typeof global.__gbMakeUiLayer",
                        "typeof Layer",
                        "typeof global.kag",
                        NULL};
                    for (int i = 0; kProbe[i]; ++i) {
                        tTJSVariant v;
                        try {
                            ttstr expr(kProbe[i]);
                            gActiveEngine->EvalExpression(expr.c_str(), &v,
                                                          NULL, TJS_W("uiProbe"), 0);
                            std::fprintf(stderr, "[uidbg] %s => %ls\n", kProbe[i],
                                         (const wchar_t *)v.GetString());
                        } catch (...) {
                            std::fprintf(stderr, "[uidbg] %s => THREW\n", kProbe[i]);
                        }
                    }
                }
                { std::fprintf(stderr, "[execStorage] fail name=%s reason=%s\n", nameU8.c_str(), gLastScriptError.c_str()); return TJS_E_FAIL; }
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(execStorage)

        // 官方 20 个系统脚本里 Scripts.eval 出现 31 次，是最常用的动态求值入口。
        TJS_BEGIN_NATIVE_METHOD_DECL(eval)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            if (!gActiveEngine) {
                gLastScriptError = "no active TJS2 engine for Scripts.eval";
                return TJS_E_FAIL;
            }
            ttstr expr(*param[0]);
            tTJSVariant local;
            tTJSVariant *out = result ? result : &local;
            try {
                gActiveEngine->EvalExpression(expr.c_str(), out, NULL,
                                             TJS_W("Scripts.eval"), 0);
            } catch (const eTJSError &e) {
                ttstr gm = e.GetMessage();
                gLastScriptError = "Scripts.eval threw";
                if (std::getenv("GALBOX_EVAL_DBG"))
                    std::fprintf(stderr, "[scripts-eval] expr=%ls err=%ls\n",
                        (const wchar_t*)expr.c_str(), (const wchar_t*)gm.c_str());
                return TJS_E_FAIL;
            } catch (...) {
                gLastScriptError = "Scripts.eval threw";
                return TJS_E_FAIL;
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(eval)

        // M2e-6：官方 UpdateConfig.tjs:93 `Scripts.exec(lines)` 执行一段
        // **脚本文本**（不是文件名）—— 把继承合并后的新 Config 内容当脚本
        // 再跑一遍，使其中 KAGWindow_config 等函数定义重新生效。
        // 与 Scripts.eval 的差别只在语义命名；底层同样是 ExecScript。
        TJS_BEGIN_NATIVE_METHOD_DECL(exec)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            if (!gActiveEngine) {
                gLastScriptError = "no active TJS2 engine for Scripts.exec";
                return TJS_E_FAIL;
            }
            ttstr code(*param[0]);
            try {
                gActiveEngine->ExecScript(code.c_str(), NULL, NULL,
                                          TJS_W("Scripts.exec"), 0);
            } catch (...) {
                CaptureCurrentException();
                if (gLastScriptError.empty())
                    gLastScriptError = "Scripts.exec threw";
                return TJS_E_FAIL;
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(exec)

        // M2e-32：`evalStorage(name, mode?)` —— 读 storage 正文，当 TJS
        // **表达式**求值后返回结果（区别于 execStorage 只执行不返回）。
        // 官方 MainWindow.tjs:1020 `scflags = Scripts.evalStorage(fn)`
        // 期望拿到一个 Dictionary；1957 `data = Scripts.evalStorage(fn, modestr)`
        // 随后读 `data.id`。这里语法走 EvalExpression，语义与 eval 一致，
        // 唯一差别是表达式正文来自 storage 而非直接参数。
        // 只在 gEvalStorageEnabled 为真时注册：负向对照关掉它，复现缺口。
        if (gEvalStorageEnabled) {
            TJS_BEGIN_NATIVE_METHOD_DECL(evalStorage)
            {
                if (numparams < 1) return TJS_E_BADPARAMCOUNT;
                ttstr name(*param[0]);
                ttstr mode;
                if (numparams >= 2 && param[1]->Type() != tvtVoid)
                    mode = *param[1];

                std::string nameU8 = WideToUtf8(name.c_str());
                // 与 execStorage 一致：先判存在，缺失文件交给调用方兜底
                // （官方 `x = %[] if x === void`）。不写 gLastScriptError，
                // 因为「存档不存在」是正常分支，不是错误。
                if (!galbox::host::IsExistentStorage(nameU8)) {
                    if (result) *result = tTJSVariant();
                    return TJS_S_OK;
                }
                iTJSTextReadStream *stream = TJSCreateTextStreamForRead(name, mode);
                if (!stream) {
                    gLastScriptError = "evalStorage: stream factory returned NULL for " +
                                       nameU8;
                    if (result) *result = tTJSVariant();
                    return TJS_S_OK;
                }
                tTJSString body;
                try {
                    stream->Read(body, 0);
                    stream->Destruct();
                } catch (...) {
                    try { stream->Destruct(); } catch (...) {}
                    gLastScriptError = "evalStorage: host read failed for " + nameU8;
                    if (result) *result = tTJSVariant();
                    return TJS_S_OK;
                }
                if (!gActiveEngine) {
                    gLastScriptError = "no active TJS2 engine for Scripts.evalStorage";
                    if (result) *result = tTJSVariant();
                    return TJS_S_OK;
                }
                tTJSVariant local;
                tTJSVariant *out = result ? result : &local;
                try {
                    gActiveEngine->EvalExpression(body.c_str(), out, NULL,
                                                 name.c_str(), 0);
                    ++gEvalStorageCalls;
                } catch (...) {
                    CaptureCurrentException();
                    if (gLastScriptError.empty())
                        gLastScriptError = "Scripts.evalStorage threw for " + nameU8;
                    return TJS_E_FAIL;
                }
                return TJS_S_OK;
            }
            TJS_END_NATIVE_STATIC_METHOD_DECL(evalStorage)
        }
        TJS_END_NATIVE_MEMBERS
    }
private:
    static tjs_uint32 ClassID;
};
tjs_uint32 tTJSNC_Scripts::ClassID = (tjs_uint32)-1;

// ---- M196：真 PSB（Packaged Struct Binary）解析 --------------------------
// 柚子社 UI-PSD 的 .pimg 是 PSB 容器（不是 Photoshop Big），root 对象含
// width/height/layers[]，每层 name/left/top/width/height/layer_type/layer_id/
// visible/opacity/group_layer_id。游戏 loadPIMG 走 `new PSBFile()` 后读
// `root.layers` 建 UI 层树；旧 ParsePimg 只是启发式扫 RIFF/WEBP 块、没有层
// 树，`[syspage uiload]` 因此建不出任何图层 → 画面为空。
// 格式照 emote-psb-rs（MIT，storycraft/emote-psb-rs）逐字节翻译。
static const uint8_t PSB_T_NULL = 0x01, PSB_T_FALSE = 0x02, PSB_T_TRUE = 0x03;
static const uint8_t PSB_T_INT_N = 0x04, PSB_T_INTARR_N = 0x0C;
static const uint8_t PSB_T_STR_N = 0x14, PSB_T_RES_N = 0x18;
static const uint8_t PSB_T_FLOAT0 = 0x1d, PSB_T_FLOAT = 0x1e, PSB_T_DOUBLE = 0x1f;
static const uint8_t PSB_T_LIST = 0x20, PSB_T_OBJECT = 0x21;

struct PsbDoc {
    std::vector<std::string> names;
    std::vector<std::string> strings;
    uint64_t resourceDataStart = 0;
    uint64_t entrypoint = 0;
    // resource 元信息：offset 相对 resourceDataStart，len 为字节数。
    std::vector<std::pair<uint64_t, uint64_t>> resources;
};

struct PsbReader {
    const std::vector<unsigned char> &b;
    size_t p;
    bool fail;
    explicit PsbReader(const std::vector<unsigned char> &_b) : b(_b), p(0), fail(false) {}
    uint8_t u8() {
        if (p >= b.size()) { fail = true; return 0; }
        return b[p++];
    }
    uint64_t uintN(int n) {
        uint64_t v = 0;
        if (n < 0 || p + (size_t)n > b.size()) { fail = true; return 0; }
        for (int i = 0; i < n; i++) v |= (uint64_t)b[p + i] << (8 * i);
        p += n;
        return v;
    }
    int64_t sintN(int n) {
        uint64_t v = 0;
        if (n < 0 || p + (size_t)n > b.size()) { fail = true; return 0; }
        for (int i = 0; i < n; i++) v |= (uint64_t)b[p + i] << (8 * i);
        if (n > 0 && n < 8 && (b[p + n - 1] & 0x80))
            for (int i = n; i < 8; i++) v |= 0xFFULL << (8 * i);
        p += n;
        return (int64_t)v;
    }
    bool uintArray(std::vector<uint64_t> &out) {
        out.clear();
        uint8_t ty = u8();
        int lenN = ty - PSB_T_INTARR_N;
        if (lenN < 1 || lenN > 8) { fail = true; return false; }
        uint64_t len = uintN(lenN);
        int sz = u8() - PSB_T_INTARR_N;
        if (sz < 1 || sz > 8) { fail = true; return false; }
        if (len > 64 * 1024 * 1024) { fail = true; return false; }
        out.reserve((size_t)len);
        for (uint64_t i = 0; i < len; i++) out.push_back(uintN(sz));
        return !fail;
    }
    void seek(size_t o) { p = o; }
};

// names = btree 前缀压缩树；strings = 偏移数组 + 紧随其后的 NUL 字符串。
static bool PsbReadNames(PsbReader &r, std::vector<std::string> &names) {
    std::vector<uint64_t> offsets, tree, indexes;
    if (!r.uintArray(offsets)) return false;
    if (!r.uintArray(tree)) return false;
    if (!r.uintArray(indexes)) return false;
    names.clear();
    for (size_t k = 0; k < indexes.size(); k++) {
        uint64_t ix = indexes[k];
        if (ix >= tree.size()) return false;
        // btree 入口：indexes[k] 只是 tree 的位置，真正的节点值是 tree[ix]。
        uint64_t i = tree[(size_t)ix];
        std::string name;
        while (i != 0) {
            if (i >= tree.size() || tree[(size_t)i] >= offsets.size()) return false;
            uint64_t nxt = tree[(size_t)i];
            uint64_t dec = i - offsets[(size_t)nxt];
            if (dec > 255) return false;
            name.push_back((char)dec);
            i = nxt;
        }
        std::reverse(name.begin(), name.end());
        names.push_back(name);
    }
    return true;
}

static bool PsbReadStrings(PsbReader &r, std::vector<std::string> &strings,
                           uint64_t dataPos) {
    std::vector<uint64_t> offs;
    if (!r.uintArray(offs)) return false;
    strings.clear();
    for (size_t k = 0; k < offs.size(); k++) {
        r.seek((size_t)(dataPos + offs[k]));
        std::string s;
        while (r.p < r.b.size()) {
            uint8_t c = r.u8();
            if (c == 0) break;
            s.push_back((char)c);
        }
        if (r.fail) return false;
        strings.push_back(s);
    }
    return true;
}

// 递归把 PSB value 解成 TJS 对象（int/real/string/Array/Dictionary）。
static bool PsbValue(PsbReader &r, const PsbDoc &doc, tTJSVariant &out) {
    uint8_t ty = r.u8();
    if (r.fail) return false;
    if (ty == PSB_T_NULL) { out.Clear(); return true; }
    if (ty == PSB_T_FALSE) { out = tTJSVariant((tjs_int)0); return true; }
    if (ty == PSB_T_TRUE) { out = tTJSVariant((tjs_int)1); return true; }
    if (ty >= PSB_T_INT_N && ty <= PSB_T_INT_N + 8) {
        out = tTJSVariant((tjs_int64)r.sintN(ty - PSB_T_INT_N));
        return !r.fail;
    }
    if (ty >= PSB_T_STR_N + 1 && ty <= PSB_T_STR_N + 4) {
        uint64_t idx = r.uintN(ty - PSB_T_STR_N);
        if (r.fail || idx >= doc.strings.size()) return false;
        out = tTJSVariant(Utf8ToWide(doc.strings[(size_t)idx].c_str()).c_str());
        return true;
    }
    if (ty >= PSB_T_RES_N + 1 && ty <= PSB_T_RES_N + 4) {
        // resource 引用：TJS 侧只拿索引（layerFilename 由脚本自己拼）。
        out = tTJSVariant((tjs_int64)r.uintN(ty - PSB_T_RES_N));
        return !r.fail;
    }
    if (ty == PSB_T_FLOAT0) { out = tTJSVariant(0.0); return true; }
    if (ty == PSB_T_FLOAT) {
        if (r.p + 4 > r.b.size()) { r.fail = true; return false; }
        float f;
        std::memcpy(&f, &r.b[r.p], 4);
        r.p += 4;
        out = tTJSVariant((double)f);
        return true;
    }
    if (ty == PSB_T_DOUBLE) {
        if (r.p + 8 > r.b.size()) { r.fail = true; return false; }
        double d;
        std::memcpy(&d, &r.b[r.p], 8);
        r.p += 8;
        out = tTJSVariant(d);
        return true;
    }
    if (ty == PSB_T_LIST) {
        std::vector<uint64_t> offs;
        if (!r.uintArray(offs)) return false;
        size_t ds = r.p;
        iTJSDispatch2 *arr = TJSCreateArrayObject();
        for (size_t i = 0; i < offs.size(); i++) {
            r.seek(ds + (size_t)offs[i]);
            tTJSVariant item;
            if (!PsbValue(r, doc, item)) { arr->Release(); return false; }
            arr->PropSetByNum(TJS_MEMBERENSURE, (tjs_int)i, &item, arr);
        }
        out = tTJSVariant(arr, arr);
        arr->Release();
        return true;
    }
    if (ty == PSB_T_OBJECT) {
        std::vector<uint64_t> nameIdx, offs;
        if (!r.uintArray(nameIdx)) return false;
        if (!r.uintArray(offs)) return false;
        size_t ds = r.p;
        iTJSDispatch2 *dict = TJSCreateDictionaryObject();
        for (size_t i = 0; i < nameIdx.size() && i < offs.size(); i++) {
            if (nameIdx[i] >= doc.names.size()) { dict->Release(); return false; }
            const std::string &nm = doc.names[(size_t)nameIdx[i]];
            r.seek(ds + (size_t)offs[i]);
            tTJSVariant val;
            if (!PsbValue(r, doc, val)) { dict->Release(); return false; }
            dict->PropSet(TJS_MEMBERENSURE, Utf8ToWide(nm.c_str()).c_str(), NULL,
                          &val, dict);
        }
        out = tTJSVariant(dict, dict);
        dict->Release();
        return true;
    }
    return false;
}

// 完整解析一个 PSB 容器，返回 root 对象（带 ref，调用者 Release）。
static iTJSDispatch2 *ParsePSBToObject(const std::vector<unsigned char> &b,
                                       std::string &err) {
    if (b.size() < 44 || std::memcmp(b.data(), "PSB", 3) != 0) {
        err = "psb:not-psb";
        return NULL;
    }
    PsbReader r(b);
    r.p = 4;  // 跳过 "PSB\0"
    uint64_t version = r.uintN(2);
    r.uintN(2);            // encrypted
    r.uintN(4);            // header length
    uint64_t nameOff = r.uintN(4);
    uint64_t strOff = r.uintN(4);
    uint64_t strData = r.uintN(4);
    uint64_t resOff = r.uintN(4);
    uint64_t resLenOff = r.uintN(4);
    uint64_t resData = r.uintN(4);
    uint64_t entry = r.uintN(4);
    if (version > 2) r.uintN(4);  // checksum
    if (r.fail) { err = "psb:bad-header"; return NULL; }

    PsbDoc doc;
    doc.resourceDataStart = resData;
    doc.entrypoint = entry;

    r.seek((size_t)nameOff);
    if (!PsbReadNames(r, doc.names)) { err = "psb:names"; return NULL; }
    r.seek((size_t)strOff);
    if (!PsbReadStrings(r, doc.strings, strData)) { err = "psb:strings"; return NULL; }

    // resources：offsets@resOff、lengths@resLenOff、data@resData。
    {
        r.seek((size_t)resOff);
        std::vector<uint64_t> resOffs;
        if (!r.uintArray(resOffs)) { err = "psb:resoffs"; return NULL; }
        r.seek((size_t)resLenOff);
        std::vector<uint64_t> resLens;
        if (!r.uintArray(resLens)) { err = "psb:reslens"; return NULL; }
        doc.resources.clear();
        for (size_t i = 0; i < resOffs.size() && i < resLens.size(); i++)
            doc.resources.push_back(std::make_pair(resOffs[i], resLens[i]));
    }

    r.seek((size_t)entry);
    tTJSVariant root;
    if (!PsbValue(r, doc, root)) { err = "psb:root"; return NULL; }
    if (root.Type() != tvtObject) { err = "psb:root-not-object"; return NULL; }
    iTJSDispatch2 *dsp = root.AsObjectNoAddRef();
    if (!dsp) { err = "psb:root-null"; return NULL; }
    dsp->AddRef();
    root.Clear();
    return dsp;
}

// M196：从 PSB 容器按 "11480.tlg" 这类 key 提取 resource 图片字节。
// loadPIMG 拼的 layerFilename = "psb://<pimg>/<id>.tlg"，对应 root["<id>.tlg"]
// 的 resource 引用。resource 数据本身是 RIFF/WEBP，原样返回交给平台解码。
static bool PsbGetResource(const std::vector<unsigned char> &b,
                           const std::string &tlgName,
                           std::vector<unsigned char> &out, std::string &err) {
    if (b.size() < 44 || std::memcmp(b.data(), "PSB", 3) != 0) {
        err = "psb:not-psb";
        return false;
    }
    PsbReader r(b);
    r.p = 4;
    uint64_t version = r.uintN(2);
    r.uintN(2);  // encrypted
    r.uintN(4);  // header length
    uint64_t nameOff = r.uintN(4);
    uint64_t strOff = r.uintN(4);
    uint64_t strData = r.uintN(4);
    uint64_t resOff = r.uintN(4);
    uint64_t resLenOff = r.uintN(4);
    uint64_t resData = r.uintN(4);
    uint64_t entry = r.uintN(4);
    if (version > 2) r.uintN(4);  // checksum
    if (r.fail) { err = "psb:bad-header"; return false; }

    PsbDoc doc;
    doc.resourceDataStart = resData;
    doc.entrypoint = entry;
    r.seek((size_t)nameOff);
    if (!PsbReadNames(r, doc.names)) { err = "psb:names"; return false; }
    r.seek((size_t)strOff);
    if (!PsbReadStrings(r, doc.strings, strData)) { err = "psb:strings"; return false; }
    {
        r.seek((size_t)resOff);
        std::vector<uint64_t> resOffs;
        if (!r.uintArray(resOffs)) { err = "psb:resoffs"; return false; }
        r.seek((size_t)resLenOff);
        std::vector<uint64_t> resLens;
        if (!r.uintArray(resLens)) { err = "psb:reslens"; return false; }
        for (size_t i = 0; i < resOffs.size() && i < resLens.size(); i++)
            doc.resources.push_back(std::make_pair(resOffs[i], resLens[i]));
    }

    // root 必须是 OBJECT；在它的 key 里找 tlgName。
    r.seek((size_t)entry);
    if (r.u8() != PSB_T_OBJECT) { err = "psb:root-not-object"; return false; }
    std::vector<uint64_t> nameIdx, offs;
    if (!r.uintArray(nameIdx) || !r.uintArray(offs)) { err = "psb:root"; return false; }
    size_t ds = r.p;
    for (size_t i = 0; i < nameIdx.size() && i < offs.size(); i++) {
        if (nameIdx[i] >= doc.names.size()) continue;
        if (doc.names[(size_t)nameIdx[i]] != tlgName) continue;
        r.seek(ds + (size_t)offs[i]);
        uint8_t ty = r.u8();
        if (!(ty >= PSB_T_RES_N + 1 && ty <= PSB_T_RES_N + 4)) {
            err = "psb:not-res";
            return false;
        }
        uint64_t resIdx = r.uintN(ty - PSB_T_RES_N);
        if (resIdx >= doc.resources.size()) { err = "psb:res-oob"; return false; }
        uint64_t ro = doc.resources[(size_t)resIdx].first;
        uint64_t rl = doc.resources[(size_t)resIdx].second;
        uint64_t start = resData + ro;
        if (start + rl > b.size()) { err = "psb:res-oob"; return false; }
        out.assign(b.begin() + (size_t)start, b.begin() + (size_t)(start + rl));
        return true;
    }
    err = "psb:key-not-found:" + tlgName;
    return false;
}

// ---- M2b：官方启动链第二个原生类 Storages -------------------------------
// 官方 kag3/template/system/Initialize.tjs 的前 30 行就调用了 13 次
// addAutoPath；之后所有系统脚本都用短文件名取文件。这里实现最小可用子集：
//   addAutoPath / isExistentStorage / getPlacedPath / chopStorageExt
// 其余 selectFile / searchCD / extractStorage* 属文件对话框与 CD 搜索，iOS 无对应物。
class tTJSNC_Storages : public tTJSNativeClass {
public:
    tTJSNC_Storages() : tTJSNativeClass(TJS_W("Storages")) {
        TJS_BEGIN_NATIVE_MEMBERS(Storages)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        TJS_BEGIN_NATIVE_METHOD_DECL(addAutoPath)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr path(*param[0]);
            galbox::host::AddAutoPath(WideToUtf8(path.c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(addAutoPath)

        TJS_BEGIN_NATIVE_METHOD_DECL(removeAutoPath)
        {
            // M85：真包 custom.tjs:160 调它。
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr path(*param[0]);
            galbox::host::RemoveAutoPath(WideToUtf8(path.c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(removeAutoPath)

        TJS_BEGIN_NATIVE_METHOD_DECL(isExistentStorage)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            bool found = galbox::host::IsExistentStorage(WideToUtf8(name.c_str()));
            if (result) *result = static_cast<tjs_int>(found ? 1 : 0);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(isExistentStorage)

        TJS_BEGIN_NATIVE_METHOD_DECL(getPlacedPath)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            std::string placed = galbox::host::GetPlacedPath(WideToUtf8(name.c_str()));
            if (result) *result = ttstr(Utf8ToWide(placed.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getPlacedPath)

        TJS_BEGIN_NATIVE_METHOD_DECL(chopStorageExt)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            std::string p = WideToUtf8(name.c_str());
            size_t slash = p.find_last_of("/\\");
            size_t dot = p.find_last_of('.');
            if (dot != std::string::npos &&
                (slash == std::string::npos || dot > slash))
                p.erase(dot);
            if (result) *result = ttstr(Utf8ToWide(p.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(chopStorageExt)

        // M2e-6：官方 UpdateConfig.tjs:83 用 Storages.getLocalName(path) 取
        // 「本地文件名」（basename，去掉目录）。官方语义见 StoragesIntf.cpp：
        // 返回路径最后一段。这里对 / 和 \ 都切，覆盖 Windows/POSIX 两种来源。
        TJS_BEGIN_NATIVE_METHOD_DECL(getLocalName)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            std::string p = WideToUtf8(name.c_str());
            size_t slash = p.find_last_of("/\\");
            std::string base = (slash == std::string::npos)
                                   ? p : p.substr(slash + 1);
            if (result) *result = ttstr(Utf8ToWide(base.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getLocalName)

        // M104：真包 world.tjs 用 Storages.getFullPath(name) 把存档目录变成
        // 绝对路径。iOS 侧没有「当前目录」概念，这里返回「游戏根 + 已解析路径」，
        // 路径分隔统一成正斜杠。
        TJS_BEGIN_NATIVE_METHOD_DECL(getFullPath)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string p = WideToUtf8(ttstr(*param[0]).c_str());
            std::string placed = galbox::host::GetPlacedPath(p);
            if (!placed.empty()) p = placed;
            for (size_t i = 0; i < p.size(); i++)
                if (p[i] == '\\') p[i] = '/';
            if (!gSys.exePath.empty() && p.size() > 0 && p[0] != '/')
            {
                bool abs = (p.size() > 1 && p[1] == ':');
                if (!abs) p = gSys.exePath + p;
            }
            if (result) *result = ttstr(Utf8ToWide(p.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getFullPath)

        // M83：官方 TJS2 的三个路径切分函数。真包 system/Initialize.tjs 是
        // 字节码，第一句就调 Storages.extractStorageName / extractStoragePath，
        // 缺一个整个 Initialize 链就断在第一行。
        TJS_BEGIN_NATIVE_METHOD_DECL(extractStorageName)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::wstring p = (const wchar_t*)ttstr(*param[0]).c_str();
            size_t slash = p.find_last_of(L"/\\");
            if (slash != std::wstring::npos) p = p.substr(slash + 1);
            if (result) *result = ttstr(p.c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(extractStorageName)

        TJS_BEGIN_NATIVE_METHOD_DECL(extractStoragePath)
        {
            // 目录部分，保留尾部隔符（官方语义，KAG 用它拼相对路径）。
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::wstring p = (const wchar_t*)ttstr(*param[0]).c_str();
            size_t slash = p.find_last_of(L"/\\");
            p = (slash == std::wstring::npos) ? std::wstring() : p.substr(0, slash + 1);
            if (result) *result = ttstr(p.c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(extractStoragePath)

        TJS_BEGIN_NATIVE_METHOD_DECL(extractStorageExt)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::wstring p = (const wchar_t*)ttstr(*param[0]).c_str();
            size_t slash = p.find_last_of(L"/\\");
            size_t dot = p.find_last_of(L'.');
            std::wstring ext;
            if (dot != std::wstring::npos &&
                (slash == std::wstring::npos || dot > slash))
                ext = p.substr(dot);
            if (result) *result = ttstr(ext.c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(extractStorageExt)

        // M2e-59：GalBox 扩展方法（官方 Storages 没有同名成员）—— 把
        // storage 读成**整段文本**交给 TJS。官方 KAGParser 是原生类，自己
        // 开流解析 scenario；我们把 KAGParser 写成 TJS 骨架，就必须有一个
        // 原生入口把文本送进来。解码走 TJSCreateTextStreamForRead（cp932），
        // 与 execStorage 同一条路径，保证 .scn 里的 SJIS 日语不会乱码。
        // 取不到时返回空串而不是抛异常：解析器自己会把它当成空剧本收尾，
        // 症状比「Member 错」可读。
        TJS_BEGIN_NATIVE_METHOD_DECL(readText)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr name(*param[0]);
            std::string nameU8 = WideToUtf8(name.c_str());
            ++gReadTextCalls;
            if (result) *result = TJS_W("");
            if (!galbox::host::IsExistentStorage(nameU8)) {
                gLastScriptError = "Storages.readText: not found: " + nameU8;
                return TJS_S_OK;
            }
            iTJSTextReadStream *stream = TJSCreateTextStreamForRead(name, ttstr());
            if (!stream) {
                gLastScriptError = "Storages.readText: cannot open: " + nameU8;
                return TJS_S_OK;
            }
            tTJSString body;
            try {
                stream->Read(body, 0);
                stream->Destruct();
            } catch (...) {
                try { stream->Destruct(); } catch (...) {}
                gLastScriptError = "Storages.readText: read failed: " + nameU8;
                return TJS_S_OK;
            }
            if (result) *result = body.c_str();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(readText)

        // M196：Storages.parsePSB(path) —— GalBox 扩展。把 .pimg（PSB 容器）
        // 整份解成 root 对象（width/height/layers[]），给 TJS 侧的 PSBFile
        // 替身用。真包 loadPIMG 走 `new PSBFile()` + `psb.load(storage)`，
        // 缺这个类就抛 Member "PSBFile" does not exist，`[syspage uiload]`
        // 建不出图层 → 画面为空。取不到/解析失败返回 void（load 判 false）。
        TJS_BEGIN_NATIVE_METHOD_DECL(parsePSB)
        {
            if (result) result->Clear();
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            // loadPIMG 传的是完整 storage（带扩展名，loadImages 已解析），
            // 这里直接开流读，不绕 autoPath（避免跨匿名命名空间依赖）。
            std::vector<unsigned char> bytes;
            std::string err;
            {
                ttstr name(Utf8ToWide(storage.c_str()).c_str());
                tTJSBinaryStream *stream = TJS::TJSCreateBinaryStreamForRead(name, ttstr());
                if (!stream) {
                    gLastImageError = "parsePSB:read:cannot-open:" + storage;
                    return TJS_S_OK;
                }
                tjs_uint64 size = stream->GetSize();
                if (size > 0 && size < (tjs_uint64)512 * 1024 * 1024) {
                    bytes.resize((size_t)size);
                    tjs_uint got = stream->Read(bytes.data(), (tjs_uint)size);
                    bytes.resize((size_t)got);
                }
                delete stream;
            }
            if (bytes.empty()) {
                gLastImageError = "parsePSB:read:empty:" + storage;
                return TJS_S_OK;
            }
            iTJSDispatch2 *root = ParsePSBToObject(bytes, err);
            if (!root) {
                gLastImageError = "parsePSB:" + err + ":" + storage;
                return TJS_S_OK;
            }
            if (result) *result = tTJSVariant(root, root);
            root->Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(parsePSB)
        TJS_END_NATIVE_MEMBERS
    }
private:
    static tjs_uint32 ClassID;
};
tjs_uint32 tTJSNC_Storages::ClassID = (tjs_uint32)-1;

// ---- M2c：官方启动链第三段 System / Debug -------------------------------
// 逐条对着 kag3/template/system/Initialize.tjs 的语句实现：
//   System.exceptionHandler = function(e){...}   → 可写属性
//   System.exePath                               → 读（拼接 "video/" 等）
//   Storages.addAutoPath(System.exePath + ...)   → 依赖上一条返回字符串
//   Debug.notice / System.osName / platformName / versionString
//   System.getTickCount()
//   System.getArgument('-ovr')
//   System.createAppLock(...) / System.inform(...) / System.exit()
// 其余成员（screenWidth/getKeyState/addContinuousHandler…）先给"不撒谎"的最小值，
// 让脚本能继续往下走，并在 JSON 里如实记录被调用了几次。

unsigned gScreenWidth = 1280;
unsigned gScreenHeight = 720;

#if defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
const char kOsName[] = "iOS";
#elif defined(__APPLE__)
const char kOsName[] = "macOS";
#elif defined(_WIN32)
const char kOsName[] = "Windows";
#else
const char kOsName[] = "POSIX";
#endif

#if defined(__aarch64__) || defined(__arm64__)
const char kPlatformName[] = "arm64";
#elif defined(__x86_64__)
const char kPlatformName[] = "x86_64";
#elif defined(_M_IX86) || defined(__i386__)
const char kPlatformName[] = "x86";
#else
const char kPlatformName[] = "unknown";
#endif

tjs_int TickCountMs() {
    using namespace std::chrono;
    static const steady_clock::time_point start = steady_clock::now();
    return static_cast<tjs_int>(
        duration_cast<milliseconds>(steady_clock::now() - start).count());
}

std::string JoinParams(tjs_int numparams, tTJSVariant **param) {
    std::string out;
    for (tjs_int i = 0; i < numparams; ++i) {
        if (!param[i]) continue;
        if (param[i]->Type() == tvtVoid) continue;
        out += WideToUtf8(ttstr(*param[i]).c_str());
    }
    return out;
}

class tTJSNC_System : public tTJSNativeClass {
public:
    tTJSNC_System() : tTJSNativeClass(TJS_W("System")) {
        TJS_BEGIN_NATIVE_MEMBERS(System)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        TJS_BEGIN_NATIVE_PROP_DECL(exePath)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(gSys.exePath.c_str()).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(exePath)

        // M197：`System.exeName` —— 真包 system.tjs 的 `setDefaultSystemArgument`
        // （default.tjs/initialEnvironment 里被 DelayedTrigger 调起来）第一句就是
        // 读它，缺了这一条整个 execDelay 抛 `Member "exeName" does not exist`，
        // 连锁把 system 层初始化打断 → SystemHook 的 hook 表建不起来 →
        // 标题页 `onSystemHookStateChanged` 永远查不到 → 菜单按钮一个都不出现。
        // Kirikiri 语义：可执行文件名（不含路径）。
        TJS_BEGIN_NATIVE_PROP_DECL(exeName)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = TJS_W("GalBoxNative");
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(exeName)

        // 同处还会读 commandLine（`System.commandLine`），缺了同样抛。
        TJS_BEGIN_NATIVE_PROP_DECL(commandLine)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = TJS_W("");
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(commandLine)

        TJS_BEGIN_NATIVE_PROP_DECL(title)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(gSys.title.c_str()).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                gSys.title = WideToUtf8(ttstr(*param).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(title)

        TJS_BEGIN_NATIVE_PROP_DECL(osName)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(kOsName).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(osName)

        TJS_BEGIN_NATIVE_PROP_DECL(platformName)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(kPlatformName).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(platformName)

        TJS_BEGIN_NATIVE_PROP_DECL(versionString)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "TJS2 %d.%d.%d (GalBox)",
                              (int)TJS::TJSVersionMajor,
                              (int)TJS::TJSVersionMinor,
                              (int)TJS::TJSVersionRelease);
                *result = ttstr(Utf8ToWide(buf).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(versionString)

        TJS_BEGIN_NATIVE_PROP_DECL(eventDisabled)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gSys.eventDisabled ? 1 : 0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                gSys.eventDisabled = (static_cast<tjs_int>(*param) != 0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(eventDisabled)

        // 官方 Initialize.tjs 第 20 行就 `System.exceptionHandler = function(e){...}`，
        // 这个属性必须可写，否则整篇脚本第一句赋值就失败。
        TJS_BEGIN_NATIVE_PROP_DECL(exceptionHandler)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                if (result) result->CopyRef(gSys.exceptionHandler);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                // 脚本写进来的是函数对象；只在这里保留引用（CopyRef 加计数）。
                // 引擎销毁前由 ClearEngineScopedDiagnostics() 清掉，避免变量
                // 比引擎活得更久。
                if (param) {
                    gSys.exceptionHandler.CopyRef(*param);
                    gSys.exceptionHandlerSet = true;
                }
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(exceptionHandler)

        TJS_BEGIN_NATIVE_PROP_DECL(screenWidth)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gScreenWidth);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(screenWidth)

        TJS_BEGIN_NATIVE_PROP_DECL(screenHeight)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gScreenHeight);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(screenHeight)

        TJS_BEGIN_NATIVE_PROP_DECL(desktopLeft)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(desktopLeft)

        TJS_BEGIN_NATIVE_PROP_DECL(desktopTop)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(desktopTop)

        TJS_BEGIN_NATIVE_PROP_DECL(desktopWidth)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gScreenWidth);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(desktopWidth)

        TJS_BEGIN_NATIVE_PROP_DECL(desktopHeight)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gScreenHeight);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(desktopHeight)

        TJS_BEGIN_NATIVE_METHOD_DECL(getTickCount)
        {
            ++gSys.tickCalls;
            if (result) *result = static_cast<tjs_int>(TickCountMs());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getTickCount)

        TJS_BEGIN_NATIVE_METHOD_DECL(inform)
        {
            ++gSys.informCalls;
            gSys.lastInform = JoinParams(numparams, param);
            PushDebugLine("[inform] " + gSys.lastInform, true);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(inform)

        // 官方语义是"终止应用"：这里只记录请求并抛 silent 异常把脚本栈解开，
        // 不真的退出进程 —— iOS 上没有可退的"应用"，但脚本必须停止执行。
        TJS_BEGIN_NATIVE_METHOD_DECL(exit)
        {
            gSys.exitRequested = true;
            throw TJS::eTJSSilent();
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(exit)

        TJS_BEGIN_NATIVE_METHOD_DECL(getArgument)
        {
            // iOS 无命令行。官方 Initialize.tjs 用它读 -ovr，返回 void 即可。
            gSys.lastArgument = JoinParams(numparams, param);
            // M83：setArgument 设过的键要能读回来（-hdresomode 决定分辨率，
            // 读回来是 void 会让 KAG 走默认 1280x720 而不是游戏要的 1080）。
            if (numparams >= 1 && param[0]->Type() == tvtString) {
                std::wstring key = (const wchar_t*)param[0]->GetString();
                std::map<std::wstring, std::wstring>::const_iterator it =
                    gSys.arguments.find(key);
                if (it != gSys.arguments.end() && result)
                    *result = ttstr(it->second.c_str());
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getArgument)

        TJS_BEGIN_NATIVE_METHOD_DECL(setArgument)
        {
            // M83：真包 startup.tjs 第 7 行 System.setArgument("-hdresomode","1080")。
            // 只做键值记录，不真的改命令行。
            if (numparams >= 2 && param[0]->Type() == tvtString) {
                std::wstring key = (const wchar_t*)param[0]->GetString();
                std::wstring value;
                if (param[1]->Type() == tvtString)
                    value = (const wchar_t*)param[1]->GetString();
                gSys.arguments[key] = value;
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(setArgument)

        TJS_BEGIN_NATIVE_METHOD_DECL(createAppLock)
        {
            // 二重起動チェック：iOS 应用天然单实例，直接放行。
            // 但键值必须原样记下来 —— 官方传的是
            // System.exePath.replace(/[^A-Za-z]/g, '_')，
            // 这个串是「脚本侧正则真的算对了」的唯一直接证据（M2d）。
            gSys.appLockKey = JoinParams(numparams, param);
            gSys.appLockGranted = true;
            if (result) *result = static_cast<tjs_int>(1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(createAppLock)

        TJS_BEGIN_NATIVE_METHOD_DECL(addContinuousHandler)
        {
            ++gSys.continuousHandlers;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(addContinuousHandler)

        TJS_BEGIN_NATIVE_METHOD_DECL(removeContinuousHandler)
        {
            if (gSys.continuousHandlers > 0) --gSys.continuousHandlers;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(removeContinuousHandler)

        TJS_BEGIN_NATIVE_METHOD_DECL(getKeyState)
        {
            // 键盘状态要等 M2d 的 iOS 输入层；现在如实返回"未按下"。
            ++gSys.getKeyStateCalls;
            if (result) *result = static_cast<tjs_int>(0);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getKeyState)

        // M2e-3：官方 KAGWindow 的类成员初始化就写了 `var saveDataLocation =
        // System.dataPath;`（MainWindow.tjs:38）—— 也就是说**实例化** KAGWindow
        // 的那一刻就会读它。M2c 建的 System 没有这个成员，于是它会挡住整条
        // 启动链。官方语义是「数据（栞）保存目录」，这里给出宿主真实的上报目录。
        // M73：真包 Initialize.tjs 头几行就读写这三个。
        // convertMode / debugWindowEnabled 官方是可读可写，inXP3archivePacked
        // 是只读（表示「脚本自己是不是待在 xp3 里」）。做成只读的那个如果
        // 被脚本写，会得到 "Invalid operation for Read-only or Write-only
        // property" —— 真包里就有这么干的，所以这里干脆给个可写口袋，
        // 记下来但不当真。
        TJS_BEGIN_NATIVE_PROP_DECL(convertMode)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(gSys.convertMode.c_str()).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                gSys.convertMode = WideToUtf8(ttstr(*param).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(convertMode)

        TJS_BEGIN_NATIVE_PROP_DECL(debugWindowEnabled)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = static_cast<tjs_int>(gSys.debugWindowEnabled ? 1 : 0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                gSys.debugWindowEnabled = (static_cast<tjs_int>(*param) != 0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(debugWindowEnabled)

        TJS_BEGIN_NATIVE_PROP_DECL(inXP3archivePacked)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                // 真值取决于当前归档是不是 .xp3：目录模式下脚本就在裸目录里，
                // 说 true 会让它把存档往包里写，写不进去。
                std::string root = galbox::host::StorageRootPath();
                bool packed = root.size() > 4 &&
                              root.compare(root.size() - 4, 4, ".xp3") == 0;
                *result = static_cast<tjs_int>(packed ? 1 : 0);
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            // 可写：真包里有脚本直接赋值，只读会抛。
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(inXP3archivePacked)

        TJS_BEGIN_NATIVE_PROP_DECL(dataPath)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                std::string p = galbox::host::StorageRootPath();
                if (!p.empty() && p[p.size() - 1] == '/')
                    p.erase(p.size() - 1);
                *result = ttstr(Utf8ToWide(p.c_str()).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_DENY_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(dataPath)

        TJS_END_NATIVE_MEMBERS
    }
private:
    static tjs_uint32 ClassID;
};
tjs_uint32 tTJSNC_System::ClassID = (tjs_uint32)-1;

class tTJSNC_Debug : public tTJSNativeClass {
public:
    tTJSNC_Debug() : tTJSNativeClass(TJS_W("Debug")) {
        TJS_BEGIN_NATIVE_MEMBERS(Debug)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        // 官方 Initialize.tjs: `var dm = Debug.message;` 然后 dm("...")。
        // 取函数值能不能用，取决于注册时存的是纯 dispatch（RegisterNCM 里
        // `val = dsp;`，不带 objthis）—— 因此这里必须用静态方法宏。
        TJS_BEGIN_NATIVE_METHOD_DECL(message)
        {
            PushDebugLine(JoinParams(numparams, param), false);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(message)

        TJS_BEGIN_NATIVE_METHOD_DECL(notice)
        {
            PushDebugLine(JoinParams(numparams, param), true);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(notice)

        TJS_BEGIN_NATIVE_METHOD_DECL(logAsError)
        {
            ++gDbg.logAsErrorCalls;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(logAsError)

        // M106：真包的 kagDiag / Utils 里会读调用栈深度做格式化缩进。
        // iOS 侧不维护 TJS 调用栈，返回 0 即可（只影响日志缩进）。
        // M127e：KAG 的致命错误报告要拿调用栈深度。以前恒 0 且实际不存在
        // （Debug.callStackDepth 读出来是 member-not-found），KAG 的错误报告
        // 自己先失败，行号/调用栈全丢。现在返回真实的 TJS 执行深度。
        // KAG 的错误报告把它当**属性**读（`Debug.callStackDepth`，不带括号），
        // 只注册方法的话照样 member-not-found，于是致命错误对话框里永远显示
        // 「Member "callStackDepth" does not exist」，真正的异常反而看不到。
        TJS_BEGIN_NATIVE_PROP_DECL(callStackDepth)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = (tjs_int)GalBoxExecDepth();
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(callStackDepth)

        // M2e-3：官方 KAGWindow 构造器里有 `Debug.logLocation = saveDataLocation;`
        // （MainWindow.tjs:290）。M2c 建的 Debug 没有这个属性，实例化 KAGWindow
        // 时会直接报成员不存在。官方语义是「日志输出目标路径」。
        TJS_BEGIN_NATIVE_PROP_DECL(logLocation)
        {
            TJS_BEGIN_NATIVE_PROP_GETTER
            {
                *result = ttstr(Utf8ToWide(gDbg.logLocation.c_str()).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_GETTER
            TJS_BEGIN_NATIVE_PROP_SETTER
            {
                gDbg.logLocation = WideToUtf8(ttstr(*param).c_str());
                return TJS_S_OK;
            }
            TJS_END_NATIVE_PROP_SETTER
        }
        TJS_END_NATIVE_STATIC_PROP_DECL(logLocation)

        TJS_END_NATIVE_MEMBERS
    }
private:
    static tjs_uint32 ClassID;
};
tjs_uint32 tTJSNC_Debug::ClassID = (tjs_uint32)-1;

// ---- M77：Plugins（原生 DLL 插件加载器）的空实现 --------------------------
// 真包的 system/Override.tjs 一进来就 Plugins.link("xxx.dll")。iOS 上没有
// DLL，也没有我们能跑的二进插件，缺这个类的直接后果是那句
// `Member "Plugins" does not exist` —— 脚本死在第一行，后面整条链不执行。
//
// 语义取舍：link 一律返回 0（失败）。这不是偷懒 —— 返回 1 会让游戏以为
// 插件真的挂上了，接着去调插件提供的函数，那时才是更难查的成员缺失；
// 返回 0 等于告诉脚本「没有这个插件」，多数游戏会安静地走降级分支。
class tTJSNC_Plugins : public tTJSNativeClass {
public:
    tTJSNC_Plugins() : tTJSNativeClass(TJS_W("Plugins")) {
        TJS_BEGIN_NATIVE_MEMBERS(Plugins)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        TJS_BEGIN_NATIVE_METHOD_DECL(link)
        {
            // 官方签名：Plugins.link(name) -> 1 成功 / 0 失败
            PushDebugLine(
                "Plugins.link 被调用（iOS 无插件）: " + JoinParams(numparams, param),
                false);
            if (result) *result = static_cast<tjs_int>(0);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(link)

        TJS_BEGIN_NATIVE_METHOD_DECL(unlink)
        {
            if (result) *result = static_cast<tjs_int>(1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(unlink)

        TJS_BEGIN_NATIVE_METHOD_DECL(getFolderList)
        {
            // 官方返回「插件搜索目录」的数组。给空数组比抛异常好。
            if (result) *result = tTJSVariant();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getFolderList)

        // M197：`Plugins.getList()` —— 已加载插件名列表（Array）。
        // 真包 sysscn/Override.tjs 的 changeUserConf 第一件事就是
        // `var l = new Array(); l.assign(Plugins.getList());`；缺这个成员，
        // getList 抛 MEMBERNOTFOUND 后上游拿到 void，紧接着的
        // `l.find("savestruct.dll")` / 数组函数调用就炸成
        // `Cannot convert the variable type ((void) to Object)`，
        // 而这一串跑在 default.tjs initialEnvironment 的 DelayedTrigger 里 ——
        // system 层初始化被打断，标题页菜单按钮全部不出现。
        // iOS 上没有 DLL 插件，空数组就是正确答案。
        TJS_BEGIN_NATIVE_METHOD_DECL(getList)
        {
            if (result) {
                iTJSDispatch2 *arr = TJSCreateArrayObject();
                *result = tTJSVariant(arr, arr);
                arr->Release();
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_STATIC_METHOD_DECL(getList)

        TJS_END_NATIVE_MEMBERS
    }
private:
    static tjs_uint32 ClassID;
};
tjs_uint32 tTJSNC_Plugins::ClassID = (tjs_uint32)-1;

void RegisterPluginsClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_Plugins();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("Plugins"), NULL, &val, global);
}

// ---- M1（⑧ 第 1 步，数据面）：Window / Layer 的可视化场景图 ---------------
// 官方 Window/Layer 是绑死 Windows tp_stub 的原生类；我们的 Layer/Window 骨架
// 现在只是纯 TJS 状态（能跑脚本，但不产出任何可画的东西）。这一层做的是
// **把脚本里的窗口与图层变成一张平台可消费的场景图**：
//   · 每个 Layer 实例分配一个稳定 id（骨架在构造里取，finalize 里释放）；
//   · 每次几何/可见性变化同步一次（骨架调 setLayer）；
//   · fillRect / drawText 记录成绘制指令（带上限，防止脚本死循环撑爆内存）；
//   · snapshot() 输出 JSON，iOS 侧 M1b 直接照它建 CALayer/UILabel。
// 这一层**不做像素合成**，也不解码图片（loadImages 仍是骨架的空实现）。
namespace {

struct VisualOp {
    int kind = 0;             // 0 = fillRect, 1 = drawText
    double x = 0, y = 0, w = 0, h = 0;
    int color = 0;            // 0xRRGGBB
    int opacity = 255;
    double size = 0;          // M4q：字号（像素）。KAG 侧 Font.height，0 = 未给
    std::string text;         // drawText 正文（UTF-8）
};

struct VisualLayer {
    int id = 0;
    int parent = -1;          // -1 = 挂在窗口根上
    double left = 0, top = 0, width = 0, height = 0;
    int opacity = 255;
    bool visible = true;
    int seq = 0;              // 创建顺序 = 叠放顺序（后建的在上面）
    std::vector<VisualOp> ops;
    // M3e：背景/立绘图像。解码后是 RGBA8888，imgW/imgH 供官方
    // setImageSize / setSizeToImageSize 使用；imagePath 是原始 storage 名。
    int imgW = 0, imgH = 0;
    // M22：本层上一次换图带过来的转场（crossfade / universal …）。宿主不自己
    // 做动画 —— 它只有同步泵、没有时间轴 —— 但要把「该怎么过渡、多少毫秒」
    // 告诉平台，iOS 那边才能真做出淡入，而不是硬切。
    int transMs = 0;
    std::string transMethod;
    std::string imagePath;
    std::vector<unsigned char> image;
    // M3g：每换一次图 rev+1，base64 只算一次（快照每帧都要，重算太贵）。
    int imageRev = 0;
    std::string imageB64;
    // M3k：上一次已经发出去的 rev。相同就只发 rev，不发 base64。
    // 快照遍历的是 const 引用，所以这个「已发送」标记必须 mutable。
    mutable int lastSentRev = -1;
    // M4k：pimg 图层。像素是内嵌 WebP，宿主不解码 —— 原样交给平台，
    // iOS 15 的 ImageIO 原生支持 WebP（CGImageSourceCreateWithData）。
    // Linux 侧只验证「块被找到、字节被取出、JSON 带了 webp」，不验证画质。
    std::string webpB64;
    int pimgBlock = -1;
    bool hasImage() const {
        return imgW > 0 && imgH > 0 && (!image.empty() || !webpB64.empty());
    }
};

struct VisualScene {
    double width = 1280, height = 720;
    bool visible = true;
    int nextId = 1;
    int seq = 0;
    int droppedOps = 0;       // 超过单层上限时丢掉的指令数（诊断用）
    std::map<int, VisualLayer> layers;
};

VisualScene gVisual;

// ---- M3f：把解好的 RGBA 交给平台 ---------------------------------------
// 场景图是 JSON，二进制只能走 base64。这里刻意不做 PNG 重编码（宿主只有
// 解码器），直接发 RGBA8888；超过 4096×4096 的图不塞进快照，只用
// imageTooLarge 标记，避免一帧几十 MB 把桥接打爆。
// ---------------------------------------------------------------------------
// M4k：pimg（yuzu soft 的 UI-PSD 容器）解析。
//   "PSB\0" / u32 ver=3 / u32 hdr=44 / 5 个分区偏移 / 名字表 / 像素区
//   像素区 = 连续的 RIFF/WEBP 块（千恋实测 27 块，全是 VP8X 容器）。
// 宿主**不解 WebP**：只把块字节原样 base64 交给平台（iOS ImageIO 原生支持）。
// M4v：真实立绘的「.tlg」在本作里其实是**整份 WebP**（RIFF/WEBP 容器，
// 1680/1680 都是）。宿主照旧不解码，只读出画布尺寸 + 把整份字节透传给平台。
// 尺寸取 VP8X / VP8L / VP8 三种头里任一个能解出来的。
static bool WebpCanvasSize(const std::vector<unsigned char> &b, int *w, int *h) {
    if (b.size() < 16 || std::memcmp(b.data(), "RIFF", 4) != 0 ||
        std::memcmp(b.data() + 8, "WEBP", 4) != 0)
        return false;
    size_t off = 12;
    while (off + 8 <= b.size()) {
        const unsigned char *p = b.data() + off;
        unsigned sz = (unsigned)p[4] | ((unsigned)p[5] << 8) |
                      ((unsigned)p[6] << 16) | ((unsigned)p[7] << 24);
        std::string four(p, p + 4);
        const unsigned char *d = p + 8;
        if (four == "VP8X" && off + 18 <= b.size()) {
            *w = 1 + (int)((unsigned)d[4] | ((unsigned)d[5] << 8) | ((unsigned)d[6] << 16));
            *h = 1 + (int)((unsigned)d[7] | ((unsigned)d[8] << 8) | ((unsigned)d[9] << 16));
            return true;
        }
        if (four == "VP8L" && off + 13 <= b.size()) {
            unsigned bits = (unsigned)d[1] | ((unsigned)d[2] << 8) |
                            ((unsigned)d[3] << 16) | ((unsigned)d[4] << 24);
            *w = 1 + (int)(bits & 0x3FFF);
            *h = 1 + (int)((bits >> 14) & 0x3FFF);
            return true;
        }
        if (four == "VP8 " && off + 18 <= b.size()) {
            *w = (int)(((unsigned)d[6] | ((unsigned)d[7] << 8)) & 0x3FFF);
            *h = (int)(((unsigned)d[8] | ((unsigned)d[9] << 8)) & 0x3FFF);
            return true;
        }
        off += 8 + sz + (sz & 1);
    }
    return false;
}

// JPEG（基线/渐进都行）在 iOS 上由 ImageIO 解，宿主只需要读出画布尺寸，
// 然后把原始字节交给平台 —— 和 WebP 块走同一条通路。
// 之所以要支持：老 gal 的背景/事件图大量是 .jpg，有些还写着 .png 却是 JPEG。
static bool JpegCanvasSize(const std::vector<unsigned char> &b, int *w, int *h) {
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return false;
    size_t off = 2;
    while (off + 4 <= b.size()) {
        if (b[off] != 0xFF) { ++off; continue; }
        unsigned char marker = b[off + 1];
        if (marker == 0xFF) { ++off; continue; }
        // 无长度的独立标记
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            off += 2;
            continue;
        }
        if (marker == 0xD9 || marker == 0xDA) return false;  // EOI / SOS 前没见到 SOF
        unsigned len = ((unsigned)b[off + 2] << 8) | (unsigned)b[off + 3];
        if (len < 2) return false;
        // SOF0..SOF15，排除 DHT(C4)/JPG(C8)/DAC(CC)
        if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 &&
            marker != 0xCC) {
            if (off + 9 > b.size()) return false;
            *h = ((int)b[off + 5] << 8) | (int)b[off + 6];
            *w = ((int)b[off + 7] << 8) | (int)b[off + 8];
            return (*w > 0 && *h > 0);
        }
        off += 2 + len;
    }
    return false;
}

struct PimgBlock { long off; long size; int w; int h; };
static bool ParsePimg(const std::vector<unsigned char> &b,
                      std::vector<std::string> *names,
                      std::vector<PimgBlock> *blocks) {
    if (b.size() < 44 || b[0] != 'P' || b[1] != 'S' || b[2] != 'B') return false;
    auto u32 = [&](size_t o) -> unsigned {
        if (o + 4 > b.size()) return 0;
        return (unsigned)b[o] | ((unsigned)b[o + 1] << 8) |
               ((unsigned)b[o + 2] << 16) | ((unsigned)b[o + 3] << 24);
    };
    unsigned namesOff = u32(20);
    unsigned parts[5] = {u32(16), u32(20), u32(24), u32(28), u32(32)};
    if (names) {
        names->clear();
        unsigned end = 0;
        for (unsigned i = 0; i < 5; ++i)
            if (parts[i] > namesOff && (end == 0 || parts[i] < end)) end = parts[i];
        if (end == 0 || end > b.size()) end = (unsigned)b.size();
        std::string cur;
        for (unsigned i = namesOff; i < end; ++i) {
            if (b[i] == 0) {
                if (!cur.empty()) names->push_back(cur);
                cur.clear();
            } else if (b[i] >= 32 && b[i] < 127) {
                cur.push_back((char)b[i]);
            }
        }
        if (!cur.empty()) names->push_back(cur);
    }
    if (blocks) {
        blocks->clear();
        size_t i = 0;
        while (i + 12 <= b.size()) {
            if (!(b[i] == 'R' && b[i+1] == 'I' && b[i+2] == 'F' && b[i+3] == 'F') ||
                !(b[i+8] == 'W' && b[i+9] == 'E' && b[i+10] == 'B' && b[i+11] == 'P')) {
                ++i; continue;
            }
            unsigned sz = u32(i + 4);
            if (sz == 0 || i + 8 + sz > b.size()) { ++i; continue; }
            PimgBlock blk{ (long)i, (long)(sz + 8), 0, 0 };
            if (i + 30 <= b.size() && b[i+12] == 'V' && b[i+13] == 'P'
                && b[i+14] == '8' && b[i+15] == 'X') {
                blk.w = (int)((unsigned)b[i+24] | ((unsigned)b[i+25] << 8)
                              | ((unsigned)b[i+26] << 16)) + 1;
                blk.h = (int)((unsigned)b[i+27] | ((unsigned)b[i+28] << 8)
                              | ((unsigned)b[i+29] << 16)) + 1;
            }
            blocks->push_back(blk);
            i += sz + 8;
        }
    }
    return true;
}

// M254：pimg(PSB) 的**图层树**。
//
// ParsePimg 只从文件里扫 RIFF/WEBP 块，能画「一张图」；但标题页要的是
// 「8 个按钮各在什么位置、叫什么名字、哪个状态」—— 这些在 PSB 的
// 对象树里（root.layers[]：name/left/top/width/height/visible/layer_id），
// layer_id 又正好是 root 里 "<id>.tlg" 的键，指向资源号（= 像素块号）。
//
// 标题页实测（uipsd/cn/title_cn.pimg）：48 层，@bg 0,0 1961x1198、
// @logo 33,60 442x188、@newgame:defo 64,328 207x54 … @exit 65,966 233x54。
// 也就是说按钮的坐标和素材**全部来自游戏自己的资源**，不需要我们编。
struct PsbNode {
    int kind = 0;   // 0 null / 1 int / 2 real / 3 string / 4 list / 5 dict / 6 resource
    long long i = 0;
    double f = 0;
    std::string s;
    long long res = -1;
    std::vector<PsbNode> arr;
    std::vector<std::pair<std::string, PsbNode>> obj;
};

struct PsbCtx {
    const std::vector<unsigned char> *d = nullptr;
    std::vector<std::string> names;
    std::vector<unsigned> strOff;
    unsigned strData = 0;
};

struct PsbArr {
    std::vector<unsigned> v;
    size_t body = 0;   // 元素区起点：第 k 项在 body + v[k]
};

struct PsbUiLayer {
    std::string name;
    int left = 0, top = 0, w = 0, h = 0, visible = 0, layerType = 0;
    long long layerId = -1;
    long long sameImage = -1;   // 共享像素：指到另一个 layer_id 的 .tlg
    long long block = -1;
};

static unsigned PsbU8(const std::vector<unsigned char> &b, size_t o) {
    return o < b.size() ? (unsigned)b[o] : 0u;
}
static unsigned long long PsbCompact(const std::vector<unsigned char> &b,
                                     size_t o, unsigned n) {
    unsigned long long v = 0;
    for (unsigned k = 0; k < n && o + k < b.size(); ++k)
        v |= ((unsigned long long)b[o + k]) << (8 * k);
    return v;
}

// PSB 数组：marker(0x0D..0x14，低位即「宽度+0x0C」) + count + 元素表。
static bool PsbArrayEx(const PsbCtx &c, size_t pos, PsbArr *out) {
    const auto &b = *c.d;
    unsigned t = PsbU8(b, pos);
    if (t < 0x0D || t > 0x14) return false;
    unsigned w = t - 0x0C;
    unsigned long long cnt = PsbCompact(b, pos + 1, w);
    size_t p = pos + 1 + w;
    unsigned et = PsbU8(b, p);
    if (et < 0x0C || et > 0x14) return false;
    unsigned ew = et - 0x0C;
    p += 1;
    if (cnt > 200000) return false;
    out->v.clear();
    out->v.reserve((size_t)cnt);
    for (unsigned long long k = 0; k < cnt; ++k)
        out->v.push_back((unsigned)PsbCompact(b, p + (size_t)k * ew, ew));
    out->body = p + (size_t)cnt * ew;
    return true;
}

static bool PsbParseNode(const PsbCtx &c, size_t pos, PsbNode *out, int depth);

static bool PsbParseNode(const PsbCtx &c, size_t pos, PsbNode *out, int depth) {
    if (depth > 60 || pos >= c.d->size()) return false;
    const auto &b = *c.d;
    unsigned t = PsbU8(b, pos);
    size_t p = pos + 1;
    if (t <= 0x01) { out->kind = 0; return true; }
    if (t == 0x02) { out->kind = 1; out->i = 0; return true; }
    if (t == 0x03) { out->kind = 1; out->i = 1; return true; }
    if (t == 0x04) { out->kind = 1; out->i = 0; return true; }
    if (t >= 0x05 && t <= 0x0C) {
        unsigned n = (t <= 0x08) ? (t - 0x04) : (t - 0x09);
        long long v = (long long)PsbCompact(b, p, n);
        if (t <= 0x08 && n > 0 && n < 8) {         // 窄整型按有符号读
            long long sign = 1LL << (n * 8 - 1);
            if (v & sign) v -= (1LL << (n * 8));
        }
        out->kind = 1; out->i = v; return true;
    }
    if (t >= 0x0D && t <= 0x14) {
        PsbArr a;
        if (!PsbArrayEx(c, pos, &a)) return false;
        out->kind = 4;
        for (size_t k = 0; k < a.v.size(); ++k) {
            PsbNode n; n.kind = 1; n.i = (long long)a.v[k];
            out->arr.push_back(n);
        }
        return true;
    }
    if (t >= 0x15 && t <= 0x18) {
        unsigned n = t - 0x14;
        unsigned idx = (unsigned)PsbCompact(b, p, n);
        out->kind = 3;
        if (idx < c.strOff.size()) {
            size_t o = c.strData + c.strOff[idx];
            while (o < b.size() && b[o]) out->s.push_back((char)b[o++]);
        }
        return true;
    }
    if (t >= 0x19 && t <= 0x1C) {
        unsigned n = t - 0x18;
        out->kind = 6;
        out->res = (long long)PsbCompact(b, p, n);
        return true;
    }
    if (t == 0x1D || t == 0x1E || t == 0x1F) {
        out->kind = 2;
        if (t == 0x1F) {
            if (p + 8 <= b.size()) { double dv; std::memcpy(&dv, b.data() + p, 8); out->f = dv; }
        } else if (p + 4 <= b.size()) {
            float fv; std::memcpy(&fv, b.data() + p, 4); out->f = fv;
        }
        return true;
    }
    if (t == 0x20) {
        PsbArr a;
        if (!PsbArrayEx(c, p, &a)) return false;
        out->kind = 4;
        for (size_t k = 0; k < a.v.size(); ++k) {
            PsbNode n;
            if (!PsbParseNode(c, a.body + a.v[k], &n, depth + 1)) return false;
            out->arr.push_back(n);
        }
        return true;
    }
    if (t == 0x21) {
        PsbArr keys, offs;
        if (!PsbArrayEx(c, p, &keys)) return false;
        if (!PsbArrayEx(c, keys.body, &offs)) return false;
        out->kind = 5;
        size_t cnt = std::min(keys.v.size(), offs.v.size());
        for (size_t k = 0; k < cnt; ++k) {
            PsbNode n;
            if (!PsbParseNode(c, offs.body + offs.v[k], &n, depth + 1)) return false;
            std::string key = (keys.v[k] < c.names.size()) ? c.names[keys.v[k]] : std::string();
            out->obj.push_back(std::make_pair(key, n));
        }
        return true;
    }
    if (t >= 0x22 && t <= 0x25) {
        unsigned n = t - 0x21;
        out->kind = 6;
        out->res = (long long)PsbCompact(b, p, n);
        return true;
    }
    return false;
}

static const PsbNode *PsbFind(const PsbNode &n, const std::string &key) {
    if (n.kind != 5) return nullptr;
    for (size_t k = 0; k < n.obj.size(); ++k)
        if (n.obj[k].first == key) return &n.obj[k].second;
    return nullptr;
}
static long long PsbInt(const PsbNode &n, const std::string &key, long long dflt) {
    const PsbNode *v = PsbFind(n, key);
    if (!v) return dflt;
    if (v->kind == 1) return v->i;
    if (v->kind == 2) return (long long)v->f;
    return dflt;
}
static std::string PsbStr(const PsbNode &n, const std::string &key) {
    const PsbNode *v = PsbFind(n, key);
    return (v && v->kind == 3) ? v->s : std::string();
}

// 任意 PSB 的 root 节点（names/strings/entry 三段头）。pimg 与
// scenelist.scn 共用这一段，只是 entry 树里的字段名不同。
static bool PsbParseRoot(const std::vector<unsigned char> &b, PsbNode *root) {
    if (b.size() < 44 || b[0] != 'P' || b[1] != 'S' || b[2] != 'B') return false;
    auto u32 = [&](size_t o) -> unsigned {
        if (o + 4 > b.size()) return 0;
        return (unsigned)b[o] | ((unsigned)b[o + 1] << 8) |
               ((unsigned)b[o + 2] << 16) | ((unsigned)b[o + 3] << 24);
    };
    PsbCtx c;
    c.d = &b;
    unsigned offNames = u32(12), offStrings = u32(16), offStrData = u32(20),
             offEntries = u32(36);
    PsbArr charset, data, indexes;
    if (!PsbArrayEx(c, offNames, &charset)) return false;
    if (!PsbArrayEx(c, charset.body, &data)) return false;
    if (!PsbArrayEx(c, data.body, &indexes)) return false;
    for (size_t k = 0; k < indexes.v.size(); ++k) {
        unsigned idx = indexes.v[k];
        std::string rev;
        if (idx >= data.v.size()) { c.names.push_back(""); continue; }
        unsigned ch = data.v[idx];
        int guard = 0;
        while (ch != 0 && guard++ < 4096) {
            if (ch >= data.v.size()) break;
            unsigned code = data.v[ch];
            if (code >= charset.v.size()) break;
            rev.push_back((char)(unsigned char)(ch - charset.v[code]));
            ch = code;
        }
        c.names.push_back(std::string(rev.rbegin(), rev.rend()));
    }
    PsbArr strOffs;
    if (!PsbArrayEx(c, offStrings, &strOffs)) return false;
    c.strOff = strOffs.v;
    c.strData = offStrData;
    return PsbParseNode(c, offEntries, root, 0);
}

// 解出 pimg 里的 UI 图层表。失败返回 false。
static bool ParsePimgUi(const std::vector<unsigned char> &b,
                        std::vector<PsbUiLayer> *out) {
    if (b.size() < 44 || b[0] != 'P' || b[1] != 'S' || b[2] != 'B') return false;
    auto u32 = [&](size_t o) -> unsigned {
        if (o + 4 > b.size()) return 0;
        return (unsigned)b[o] | ((unsigned)b[o + 1] << 8) |
               ((unsigned)b[o + 2] << 16) | ((unsigned)b[o + 3] << 24);
    };
    PsbCtx c;
    c.d = &b;
    // 头 44 字节里 8 个 u32：headerLen / names / strings / stringsData /
    // chunkOffsets / chunkLengths / chunkData / entries。entry 树在 u32(36)。
    unsigned offNames = u32(12), offStrings = u32(16), offStrData = u32(20),
             offEntries = u32(36);
    // 名字表：charset / namesData / nameIndexes 三个整型数组
    PsbArr charset, data, indexes;
    if (!PsbArrayEx(c, offNames, &charset)) return false;
    if (!PsbArrayEx(c, charset.body, &data)) return false;
    if (!PsbArrayEx(c, data.body, &indexes)) return false;
    for (size_t k = 0; k < indexes.v.size(); ++k) {
        unsigned idx = indexes.v[k];
        std::string rev;
        if (idx >= data.v.size()) { c.names.push_back(""); continue; }
        unsigned ch = data.v[idx];
        int guard = 0;
        while (ch != 0 && guard++ < 4096) {
            if (ch >= data.v.size()) break;
            unsigned code = data.v[ch];
            if (code >= charset.v.size()) break;
            rev.push_back((char)(unsigned char)(ch - charset.v[code]));
            ch = code;
        }
        c.names.push_back(std::string(rev.rbegin(), rev.rend()));
    }
    // 字符串表：偏移数组 + 数据区
    PsbArr strOffs;
    if (!PsbArrayEx(c, offStrings, &strOffs)) return false;
    c.strOff = strOffs.v;
    c.strData = offStrData;
    PsbNode root;
    if (!PsbParseNode(c, offEntries, &root, 0)) return false;
    const PsbNode *layers = PsbFind(root, "layers");
    if (!layers || layers->kind != 4) return false;
    out->clear();
    for (size_t k = 0; k < layers->arr.size(); ++k) {
        const PsbNode &L = layers->arr[k];
        PsbUiLayer u;
        u.name = PsbStr(L, "name");
        u.left = (int)PsbInt(L, "left", 0);
        u.top = (int)PsbInt(L, "top", 0);
        u.w = (int)PsbInt(L, "width", 0);
        u.h = (int)PsbInt(L, "height", 0);
        u.visible = (int)PsbInt(L, "visible", 0);
        u.layerType = (int)PsbInt(L, "layer_type", 0);
        u.layerId = PsbInt(L, "layer_id", -1);
        u.sameImage = PsbInt(L, "same_image", -1);
        // 像素两条路：自己的 `<layer_id>.tlg`，或者共享的 `<same_image>.tlg`。
        // 8 按钮版的 :defo 层都只有 same_image（实测 @newgame:defo y=328 的
        // layer_id=2293 无资源，same_image=2437 → 资源 6），不解析这条就
        // 只有 over/on 有图、默认态全空。
        auto lookup = [&](long long id) -> long long {
            if (id < 0) return -1;
            char key[32];
            std::snprintf(key, sizeof(key), "%lld.tlg", id);
            const PsbNode *res = PsbFind(root, key);
            return (res && res->kind == 6) ? res->res : -1;
        };
        u.block = lookup(u.layerId);
        if (u.block < 0) u.block = lookup(u.sameImage);
        out->push_back(u);
    }
    return true;
}

// pimg（PSB）容器里挑出「那一整张图」。
//
// 事件 CG 与 PSD UI 都用这个容器：一个 pimg 里几十个 RIFF/WEBP 块（整图 +
// 按钮的各状态）。宿主只需要能画的那一张，所以取块策略按「谁最像整图」：
//   ① 块数 == 名字数且有 `#` 开头的基名（`#bg` 这种没有 `:状态` 后缀）→ 取它；
//   ② 否则取**像素面积最大**的块（CG 主体最大，按钮/边框都是小件）；
//   ③ 面积拿不到（VP8X 头缺失）就退回「字节最大」。
// 拿不到任何块就报错，别静默画一张黑图。
static bool PimgPickImage(const std::vector<unsigned char> &b,
                          std::vector<unsigned char> *out,
                          int *pw, int *ph, std::string *err) {
    std::vector<std::string> names;
    std::vector<PimgBlock> blocks;
    if (!ParsePimg(b, &names, &blocks)) {
        if (err) *err = "pimg:not-psb";
        return false;
    }
    if (blocks.empty()) {
        if (err) *err = "pimg:no-webp-block";
        return false;
    }
    size_t best = 0;
    long bestArea = -1;
    long bestSize = -1;
    for (size_t i = 0; i < blocks.size(); ++i) {
        long area = (long)blocks[i].w * (long)blocks[i].h;
        if (area > bestArea || (area == bestArea && blocks[i].size > bestSize)) {
            bestArea = area;
            bestSize = blocks[i].size;
            best = i;
        }
    }
    if (names.size() == blocks.size() && best < names.size()) {
        for (size_t i = 0; i < names.size(); ++i) {
            if (!names[i].empty() && names[i][0] == '#' &&
                names[i].find(':') == std::string::npos) {
                best = i;
                break;
            }
        }
    }
    const PimgBlock &blk = blocks[best];
    if (blk.off < 0 || blk.size <= 0 ||
        (size_t)blk.off + (size_t)blk.size > b.size()) {
        if (err) *err = "pimg:block-out-of-range";
        return false;
    }
    out->assign(b.begin() + blk.off, b.begin() + blk.off + blk.size);
    if (pw) *pw = blk.w;
    if (ph) *ph = blk.h;
    if (out->size() < 16 || (*out)[0] != 'R' || (*out)[8] != 'W') {
        if (err) *err = "pimg:block-not-webp";
        return false;
    }
    return true;
}

// M30：已播过的对白行（0 .. gScnCursor 之间的 Say/Narr）。
static bool gScnIsLine(const galbox::KagNode &n) {
    return n.type == galbox::KagType::Say || n.type == galbox::KagType::Narr;
}
static size_t gScnPlayedLines() {
    size_t n = 0;
    for (size_t i = 0; i < gScnNodes.size() && i < gScnCursor; ++i)
        if (gScnIsLine(gScnNodes[i])) ++n;
    return n;
}
// M45：第 want 行对白对应的**节点下标**。历史面板点一行就能跳回去 ——
// 只给文本没有下标，那条路走不通。
static long long gScnPlayedLineNode(int want) {
    if (want < 0) return -1;
    int n = 0;
    for (size_t i = 0; i < gScnNodes.size() && i < gScnCursor; ++i) {
        if (!gScnIsLine(gScnNodes[i])) continue;
        if (n++ != want) continue;
        return (long long)i;
    }
    return -1;
}

static std::string gScnPlayedLine(int want) {
    if (want < 0) return std::string();
    int n = 0;
    for (size_t i = 0; i < gScnNodes.size() && i < gScnCursor; ++i) {
        if (!gScnIsLine(gScnNodes[i])) continue;
        if (n++ != want) continue;
        const galbox::KagNode &nd = gScnNodes[i];
        return nd.who + nd.text;
    }
    return std::string();
}

// M37：把 meta 文件拆成「时间」与「那一句」。两段都可能有中文。
// （ReadStorageBytes 定义在后面，这里先声明 —— 它只吃 std::string。）
static bool ReadStorageBytes(const std::string &storage,
                             std::vector<unsigned char> &out,
                             std::string &err);
// M42/M43：meta 第 idx 行（0 起）。旧档只有 3 行，取不到就返回空串。
static std::string ScnSlotMetaLine(int slot, int idx) {
    std::vector<unsigned char> raw;
    std::string err;
    if (!ReadStorageBytes(ScnSlotMetaFile(slot), raw, err) || raw.empty())
        return std::string();
    const std::string text(raw.begin(), raw.end());
    size_t pos = 0;
    for (int i = 0; i < idx; ++i) {
        pos = text.find('\n', pos);
        if (pos == std::string::npos) return std::string();
        ++pos;
    }
    const size_t e = text.find('\n', pos);
    if (e == std::string::npos) return text.substr(pos);
    return text.substr(pos, e - pos);
}

static std::string ScnSlotMetaBg(int slot) { return ScnSlotMetaLine(slot, 3); }
static std::string ScnSlotMetaBgm(int slot) { return ScnSlotMetaLine(slot, 4); }
static std::string ScnSlotMetaFg(int slot) { return ScnSlotMetaLine(slot, 5); }

// M44：把 "storage|dress|face" 里的第 idx 段取出来送给 TJS。
// 必须是**类外**的自由函数 —— 普通 C++ 函数插进 TJS_BEGIN_NATIVE_MEMBERS
// 的类体里会直接编译失败（踩过一次）。
// M48：meta 第 6 行现在是 `s0|d0|f0#s1|d1|f1#s2|d2|f2`。旧的单组格式
// （没有 `#`）仍然当第 0 组读，老存档不会坏。
static std::string ScnFgGroup(const std::string &all, int fgIdx) {
    if (all.empty()) return std::string();
    size_t a = 0;
    for (int i = 0; i < fgIdx; ++i) {
        a = all.find('#', a);
        if (a == std::string::npos) return std::string();
        ++a;
    }
    const size_t b = all.find('#', a);
    return (b == std::string::npos) ? all.substr(a) : all.substr(a, b - a);
}

static std::string ScnFgPartAt(int slot, int fgIdx, int idx) {
    const std::string all = ScnFgGroup(ScnSlotMetaFg(slot), fgIdx);
    if (all.empty()) return std::string();
    size_t a = 0;
    for (int i = 0; i < idx; ++i) {
        a = all.find('|', a);
        if (a == std::string::npos) return std::string();
        ++a;
    }
    if (a >= all.size()) return std::string();
    const size_t b = all.find('|', a);
    return (b == std::string::npos) ? all.substr(a) : all.substr(a, b - a);
}

static std::string ScnFgPart(int slot, int idx) { return ScnFgPartAt(slot, 0, idx); }

static void ScnSlotMetaParts(int slot, std::string &stamp, std::string &line) {
    stamp.clear();
    line.clear();
    std::vector<unsigned char> raw;
    std::string err;
    if (!ReadStorageBytes(ScnSlotMetaFile(slot), raw, err) || raw.empty()) return;
    const std::string text(raw.begin(), raw.end());
    const size_t p1 = text.find('\n');
    if (p1 == std::string::npos) { stamp = text; return; }
    stamp = text.substr(0, p1);
    const size_t p2 = text.find('\n', p1 + 1);
    if (p2 == std::string::npos) line = text.substr(p1 + 1);
    else line = text.substr(p1 + 1, p2 - p1 - 1);
}

static std::string Base64Encode(const unsigned char *data, size_t len) {
    static const char *kTbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((len + 2) / 3 * 4);
    size_t i = 0;
    while (i + 2 < len) {
        unsigned int v = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out.push_back(kTbl[(v >> 6) & 63]);
        out.push_back(kTbl[v & 63]);
        i += 3;
    }
    if (i < len) {
        unsigned int v = data[i] << 16;
        if (i + 1 < len) v |= data[i + 1] << 8;
        out.push_back(kTbl[(v >> 18) & 63]);
        out.push_back(kTbl[(v >> 12) & 63]);
        out.push_back(i + 1 < len ? kTbl[(v >> 6) & 63] : '=');
        out.push_back('=');
    }
    return out;
}

// ---- M3e：PNG 解码（最小实现） -----------------------------------------
// 只做 KAG 实际用到的子集：8bit、非隔行、灰度/灰度+alpha/RGB/RGBA/调色板。
// 解码链路 = 解析 IHDR/PLTE/IDAT → zlib inflate → 逐行反滤波 → RGBA8888。
// 商业游戏里还有 JPEG/WebP/动画 PNG，留给后续；这里先让 bg 真的产出像素。
struct DecodedImage {
    int w = 0, h = 0;
    bool ok = false;
    std::string err;
    std::vector<unsigned char> rgba;
};

static unsigned long PngBE32(const unsigned char *p) {
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

static bool InflateAll(const std::vector<unsigned char> &in,
                       std::vector<unsigned char> &out, size_t hint,
                       std::string &err) {
    z_stream zs;
    std::memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK) { err = "inflateInit"; return false; }
    zs.next_in = const_cast<Bytef *>(in.data());
    zs.avail_in = (uInt)in.size();
    out.clear();
    out.resize(hint ? hint : 65536);
    size_t off = 0;
    bool ok = false;
    for (int guard = 0; guard < 4096; ++guard) {
        if (off + 65536 > out.size()) out.resize(out.size() * 2 + 65536);
        zs.next_out = reinterpret_cast<Bytef *>(out.data() + off);
        zs.avail_out = (uInt)(out.size() - off);
        int rc = inflate(&zs, Z_NO_FLUSH);
        off = out.size() - zs.avail_out;
        if (rc == Z_STREAM_END) { ok = true; break; }
        if (rc != Z_OK) {
            if (rc == Z_BUF_ERROR && zs.avail_in == 0) err = "truncated";
            else err = "inflate=" + std::to_string(rc);
            break;
        }
    }
    inflateEnd(&zs);
    out.resize(off);
    return ok;
}

static DecodedImage DecodePNG(std::vector<unsigned char> &bytes) {
    DecodedImage img;
    const size_t n = bytes.size();
    if (n < 8 || std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) != 0) {
        img.err = "not-png";
        return img;
    }
    size_t pos = 8;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
    std::vector<unsigned char> idat;
    std::vector<unsigned char> plte;
    std::vector<unsigned char> trns;
    int seenIhdr = 0;
    while (pos + 8 <= n) {
        unsigned long len = PngBE32(&bytes[pos]);
        std::string type(bytes.begin() + pos + 4, bytes.begin() + pos + 8);
        if (pos + 12 + len > n) { img.err = "chunk-overflow"; return img; }
        const unsigned char *data = &bytes[pos + 8];
        if (type == "IHDR") {
            if (len < 13) { img.err = "ihdr-short"; return img; }
            w = (int)PngBE32(data);
            h = (int)PngBE32(data + 4);
            depth = data[8];
            ctype = data[9];
            interlace = data[12];
            seenIhdr = 1;
        } else if (type == "PLTE") {
            plte.assign(data, data + len);
        } else if (type == "tRNS") {
            trns.assign(data, data + len);
        } else if (type == "IDAT") {
            idat.insert(idat.end(), data, data + len);
        } else if (type == "IEND") {
            break;
        }
        pos += 12 + len;
    }
    if (!seenIhdr || w <= 0 || h <= 0) { img.err = "no-ihdr"; return img; }
    if (depth != 8) { img.err = "depth=" + std::to_string(depth); return img; }
    if (interlace != 0) { img.err = "interlaced"; return img; }
    int channels = 0;
    switch (ctype) {
        case 0: channels = 1; break;
        case 2: channels = 3; break;
        case 3: channels = 1; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: img.err = "colortype=" + std::to_string(ctype); return img;
    }
    if (ctype == 3 && plte.empty()) { img.err = "palette-missing"; return img; }
    std::vector<unsigned char> raw;
    size_t stride = (size_t)w * channels;
    std::string zerr;
    if (!InflateAll(idat, raw, (stride + 1) * (size_t)h, zerr)) {
        img.err = "inflate:" + zerr;
        return img;
    }
    if (raw.size() < (stride + 1) * (size_t)h) { img.err = "raw-short"; return img; }
    std::vector<unsigned char> pixels(stride * (size_t)h, 0);
    int bpp = channels;
    size_t rp = 0;
    for (int y = 0; y < h; ++y) {
        int filter = raw[rp++];
        const unsigned char *src = &raw[rp];
        unsigned char *dst = &pixels[(size_t)y * stride];
        rp += stride;
        for (size_t x = 0; x < stride; ++x) {
            int a = (x >= (size_t)bpp) ? dst[x - bpp] : 0;
            int b = (y > 0) ? pixels[(size_t)(y - 1) * stride + x] : 0;
            int c = (y > 0 && x >= (size_t)bpp) ? pixels[(size_t)(y - 1) * stride + x - bpp] : 0;
            int v = src[x];
            switch (filter) {
                case 0: break;
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) / 2; break;
                case 4: {
                    int p = a + b - c;
                    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                    v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                    break;
                }
                default: img.err = "filter=" + std::to_string(filter); return img;
            }
            dst[x] = (unsigned char)(v & 0xFF);
        }
    }
    img.w = w;
    img.h = h;
    img.rgba.resize((size_t)w * h * 4);
    for (size_t i = 0, npix = (size_t)w * h; i < npix; ++i) {
        unsigned char *o = &img.rgba[i * 4];
        const unsigned char *p = &pixels[i * channels];
        if (ctype == 0) { o[0] = o[1] = o[2] = p[0]; o[3] = 255; }
        else if (ctype == 4) { o[0] = o[1] = o[2] = p[0]; o[3] = p[1]; }
        else if (ctype == 2) { o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = 255; }
        else if (ctype == 6) { o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = p[3]; }
        else {  // ctype 3：调色板
            unsigned idx = p[0];
            if ((size_t)idx * 3 + 2 < plte.size()) {
                o[0] = plte[idx * 3]; o[1] = plte[idx * 3 + 1]; o[2] = plte[idx * 3 + 2];
                o[3] = (idx < trns.size()) ? trns[idx] : 255;
            } else { o[0] = o[1] = o[2] = 0; o[3] = 255; }
        }
    }
    img.ok = true;
    return img;
}

// 从 storage 读整块字节（走宿主自己的流实现，XP3 / 散文件都能读）。
// M125：KAG 的 autoPath。剧本里写的是**裸名**（"messageframe"、"_24_5"），
// 真文件在 image/ · bgimage/ · fgimage/ 下，扩展名还可能不写。TJS 侧
// Storages 有 autoPath，但 decodeImage 是宿主原生方法，走的是裸
// TJSCreateBinaryStreamForRead —— 于是真实包里「有图也不显示」，而且
// 只记一条 imageError，看起来像解码器坏了。这里按官方搜索顺序补一遍。
static bool ReadImageStorageBytes(const std::string &storage,
                                  std::vector<unsigned char> &out,
                                  std::string &err) {
    // ⚠️ 这个运行时的 TJSCreateBinaryStreamForRead 对**不存在的路径**也会
    // 返回一个 0 字节的流，于是 ReadStorageBytes 会「成功」并给出空数据；
    // autoPath 就永远轮不到。（KAG3 demo 的 `_24_5` 在 bgimage/ 下是
    // JPEG，却一直报 decode:not-png、n=0 —— 就是这么来的。）
    if (ReadStorageBytes(storage, out, err) && !out.empty()) return true;
    if (storage.empty()) return false;
    const size_t slash = storage.rfind('/');
    const std::string base = (slash == std::string::npos) ? storage
                                                          : storage.substr(slash + 1);
    const bool hasDot = base.find('.') != std::string::npos;
    if (slash == std::string::npos) {
        // 官方 autoPath 之外，补两个真实 pack 里常见的：system/（行末
        // 换行图 PageBreak/LineBreak）与 rule/（转场遮罩 trans1/nami）。
        // M129h：`image/sys/` 是这套 KAGEX 放系统图的地方。`sysscn/sqscr.tjs`
        // 里 `sqscrMaskFile = "sqscrmask"` 是**裸名**，真文件叫
        // `image/sys/sqscrmask.png` —— 少了这一层目录，「屏幕遮罩」永远
        // 报成 read:cannot-open:sqscrmask（M129g 的 imageFailReason）。
        // M129k：`evimage/` 是**事件 CG** 的家（千恋 410 件 / 166 MB），
        // 资源站包也普遍用它；少了这层目录，剧情一到 CG 事件就只会
        // 报 read:cannot-open。`thum/` 是章节缩略图，顺手一起认。
        static const char *kDirs[] = {"image/", "image/sys/", "bgimage/", "fgimage/",
                                      "evimage/", "thum/",
                                      "bg/", "fg/", "graphics/", "cg/",
                                      "system/", "rule/"};
        static const char *kExts[] = {"", ".png", ".tlg", ".jpg", ".jpeg",
                                      ".webp", ".bmp"};
        for (const char *d : kDirs) {
            for (const char *e : kExts) {
                if (hasDot && e[0] != '\0') continue;
                const std::string cand = std::string(d) + storage + e;
                if (ReadStorageBytes(cand, out, err) && !out.empty()) return true;
            }
        }
    }
    return false;
}


static bool ReadPsbStorage(const std::string &storage,
                           std::vector<unsigned char> &out,
                           std::string &err);

static bool ReadStorageBytes(const std::string &storage,
                             std::vector<unsigned char> &out,
                             std::string &err) {
    // M196：psb://<pimg>/<id>.tlg —— loadPIMG 给图层拼的虚拟路径，指向 PSB
    // 容器里的 resource 图片（WebP）。走 TJSCreateBinaryStreamForRead 读不到，
    // 这里先按协议解析再落回通用读取。
    if (storage.rfind("psb://", 0) == 0)
        return ReadPsbStorage(storage, out, err);
    ttstr name(Utf8ToWide(storage.c_str()).c_str());
    tTJSBinaryStream *stream = TJS::TJSCreateBinaryStreamForRead(name, ttstr());
    if (!stream) { err = "cannot-open"; return false; }
    tjs_uint64 size = stream->GetSize();
    out.resize((size_t)size);
    if (size) {
        tjs_uint got = stream->Read(out.data(), (tjs_uint)size);
        out.resize((size_t)got);
    }
    delete stream;
    return true;
}

// M196：解析 "psb://<pimg>/<id>.tlg"。layerFilename 里只留了 pimg 的 basename
// （loadPIMG 用 extractStorageName），目录得按 autoPath 补 —— uipsd/、uipsd/cn/
// 等是柚子社这套 UI 的家。
static bool ReadPsbStorage(const std::string &storage,
                           std::vector<unsigned char> &out,
                           std::string &err) {
    std::string rest = storage.substr(6);  // 去掉 "psb://"
    size_t slash = rest.rfind('/');
    if (slash == std::string::npos) { err = "psb:bad-path"; return false; }
    std::string pimgBase = rest.substr(0, slash);
    std::string tlgName = rest.substr(slash + 1);
    if (pimgBase.empty() || tlgName.empty()) { err = "psb:bad-path"; return false; }

    std::vector<unsigned char> bytes;
    std::string readErr;
    static const char *kPimgDirs[] = {"",          "uipsd/",    "uipsd/cn/",
                                      "uipsd/jp/", "uipsd/en/", "uipsd/tw/",
                                      "image/",    "image/sys/"};
    for (const char *d : kPimgDirs) {
        std::string cand = std::string(d) + pimgBase;
        if (ReadStorageBytes(cand, bytes, readErr) && !bytes.empty())
            return PsbGetResource(bytes, tlgName, out, err);
    }
    err = "psb:pimg-not-found:" + pimgBase;
    return false;
}

// M129h：pimg 解析自检。样本里原本一张 .pimg 都没有（uipsd/ 只有 _func），
// 于是 `pimgNames=0 / pimgBlocks=0` 到底该怪「没人请求」还是「解析器不对」，
// 一直分不清。GALBOX_PIMG_TEST=<storage> 时启动阶段直接对真文件跑一遍。
static void GbPimgSelfTest() {
    static bool done = false;
    if (done) return;
    const char *want = std::getenv("GALBOX_PIMG_TEST");
    if (!want || !*want) return;
    done = true;
    std::vector<unsigned char> bytes;
    std::string err;
    if (!ReadStorageBytes(want, bytes, err)) {
        std::fprintf(stderr, "[pimgtest] %s -> read failed (%s)\n", want, err.c_str());
        return;
    }
    std::vector<std::string> names;
    std::vector<PimgBlock> blocks;
    const bool ok = ParsePimg(bytes, &names, &blocks);
    std::fprintf(stderr, "[pimgtest] %s bytes=%lu ok=%d names=%lu blocks=%lu",
                 want, (unsigned long)bytes.size(), (int)ok,
                 (unsigned long)names.size(), (unsigned long)blocks.size());
    for (size_t i = 0; i < names.size() && i < 6; ++i)
        std::fprintf(stderr, " [%s]", names[i].c_str());
    // M129k：顺带把「真的能挑出一张图」也验掉 —— 只证明容器解得开，不代表
    // 能画；这一步直接走 decodeImage 用的同一个取块函数。
    std::vector<unsigned char> picked;
    int pw = 0, ph = 0;
    std::string perr;
    if (PimgPickImage(bytes, &picked, &pw, &ph, &perr))
        std::fprintf(stderr, " pick=%dx%d bytes=%lu",
                     pw, ph, (unsigned long)picked.size());
    else
        std::fprintf(stderr, " pick=FAIL(%s)", perr.c_str());
    std::fprintf(stderr, "\n");
}

std::string JsonEscape(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out;
}

}  // namespace

// ---- M12：TJS2 侧的音频出口 ---------------------------------------------
// 骨架里的 WaveSoundBuffer / SESoundBuffer 一直只记状态不出声。真游戏的声音
// 是从 SE.tjs / BGM.tjs 一路 open()+play() 下来的，所以出声的口子就开在
// 这里：TJS 调 GalBoxSound.play，宿主按 storage 前缀分到 playse / playbgm /
// playvoice，平台侧（iOS）把它接进同一个混音器 —— KAG 那条链用的也是它。
static long long gSoundPlays = 0;
static long long gSoundStops = 0;
static std::string gLastSound;

typedef void (*GalBoxSoundSink)(void *ctx, const char *verb,
                               const char *storage, double volume, int loop);
static GalBoxSoundSink gSoundSink = nullptr;
static void *gSoundSinkCtx = nullptr;

static std::string SoundVerbFor(const std::string &storage) {
    std::string low;
    low.reserve(storage.size());
    for (char c : storage) low += (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
    for (char &c : low) if (c == '\\') c = '/';
    // 语音和 BGM 在 data.xp3 里分目录放，先认目录再谈别的。
    if (low.find("voice") != std::string::npos) return "playvoice";
    if (low.find("bgm") != std::string::npos) return "playbgm";
    return "playse";
}

extern "C" void GalBoxTJS2SetSoundSink(void *ctx, GalBoxSoundSink fn) {
    gSoundSinkCtx = ctx;
    gSoundSink = fn;
}

class tTJSNC_GalBoxSound : public tTJSNativeClass {
public:
    tTJSNC_GalBoxSound() : tTJSNativeClass(TJS_W("GalBoxSound")) {
        TJS_BEGIN_NATIVE_MEMBERS(GalBoxSound)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        TJS_BEGIN_NATIVE_METHOD_DECL(play)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            const std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            if (storage.empty()) return TJS_S_OK;
            const double vol = (numparams >= 2) ? (double)*param[1] : -1.0;
            const int loop = (numparams >= 3) ? (int)(*param[2]) : 0;
            ++gSoundPlays;
            gLastSound = storage;
            if (gSoundSink) {
                const std::string verb = SoundVerbFor(storage);
                gSoundSink(gSoundSinkCtx, verb.c_str(), storage.c_str(), vol, loop);
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(play)

        TJS_BEGIN_NATIVE_METHOD_DECL(stop)
        {
            const std::string storage =
                (numparams >= 1) ? WideToUtf8(ttstr(*param[0]).c_str()) : std::string();
            ++gSoundStops;
            if (gSoundSink) {
                std::string verb = SoundVerbFor(storage);
                // play → stop 的对照：playse → stopse / playbgm → stopbgm。
                if (verb.compare(0, 4, "play") == 0) verb = "stop" + verb.substr(4);
                gSoundSink(gSoundSinkCtx, verb.c_str(), storage.c_str(), -1.0, 0);
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(stop)

        TJS_END_NATIVE_MEMBERS
    }
    static tjs_uint32 ClassID;
};

tjs_uint32 tTJSNC_GalBoxSound::ClassID = (tjs_uint32)-1;

void RegisterGalBoxSoundClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_GalBoxSound();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("GalBoxSound"), NULL, &val, global);
}

// M21：解析 .scn 并落盘 + 缓存节点。native 的 loadScnScript 与读档共用这一条。
static std::map<std::string, std::vector<std::vector<std::string>>> gKselGroups;
// M26：标签名 → 节点下标。Choice 的目标是 "*标签"，要落到游标上只能查这张表。
static std::map<std::string, size_t> gScnLabels;
// M293：**章节是否读过**。开播一章就记一笔（内存 + 落盘一个占位 visited），
// 这样章节回览能区分「读过可跳」与「没读不能跳」，重启后也还在。
static std::set<std::string> gScnReadStorages;
// M293：**存档落点必须带「从哪个标签跳过来的」**。`[jump target=*label]` 会让
// 游标跳跃前进，于是「线性下标 52」在重开同一本剧本后指向的是另一条分支 ——
// 实测读档差 1–3 句、甚至跳到了别的分支。这里记下最近一次落脚的标签与
// 该标签之后的下标，存档写「标签 + 相对偏移」，读档就能精确回到同一句。
static std::string gScnAnchorLabel;
static size_t gScnAnchorBase = 0;
// M49：章节回览要按**剧本顺序**列章节，map 是字典序 —— 单独存一份排序好的。
static std::vector<std::pair<size_t, std::string>> gScnLabelList;

static void ScnRebuildLabelList() {
    gScnLabelList.clear();
    for (auto &kv : gScnLabels) gScnLabelList.push_back(std::make_pair(kv.second, kv.first));
    std::sort(gScnLabelList.begin(), gScnLabelList.end(),
              [](const std::pair<size_t, std::string> &a,
                 const std::pair<size_t, std::string> &b) {
                  if (a.first != b.first) return a.first < b.first;
                  return a.second < b.second;
              });
}
static long long gScnChooses = 0;

static std::vector<std::string> SplitQuotedArgs(const std::wstring &s) {
    std::vector<std::string> out;
    std::wstring cur;
    bool q = false;
    for (wchar_t c : s) {
        if (c == L'"') {
            if (q) { out.push_back(WideToUtf8(cur.c_str())); cur.clear(); q = false; }
            else { q = true; cur.clear(); }
        } else if (q) {
            cur.push_back(c);
        }
    }
    return out;
}

// 扫整本文本，收所有 [select ...] 的参数组（引号内不认 ]）。
static size_t CollectSelectGroups(const std::wstring &w,
                                  std::vector<std::vector<std::string>> &groups) {
    size_t i = 0;
    while (groups.size() < 256) {
        const size_t at = w.find(L"[select", i);
        if (at == std::wstring::npos) break;
        const size_t after = at + 7;
        // [selects] 之类不算；必须是空白或 ]
        if (after < w.size()) {
            const wchar_t nx = w[after];
            if (nx != L' ' && nx != L'\t' && nx != L']' && nx != L'\r' && nx != L'\n') {
                i = after;
                continue;
            }
        }
        size_t j = after;
        bool q = false;
        std::wstring body;
        bool closed = false;
        for (; j < w.size(); ++j) {
            const wchar_t c = w[j];
            if (c == L'"') q = !q;
            if (!q && c == L']') { ++j; closed = true; break; }
            if (!q && (c == L'\r' || c == L'\n')) break;   // 单行标签
            body.push_back(c);
        }
        if (closed) groups.push_back(SplitQuotedArgs(body));
        i = (j > at) ? j : at + 7;
    }
    return groups.size();
}

static bool LoadScnIntoCache(const std::string &storage) {
        std::vector<unsigned char> bytes;
        std::string err;
        if (!ReadStorageBytes(storage, bytes, err)) {
            gScnPlayError = "read:" + err + ":" + storage;
            return false;
        }
        // M5：.scn 里的资源名是**游戏图鉴名**（"画面_黒"、"朝武_自室m"），
        // 不是 archive 文件名。XP3Archive::resolveResource 已经验证过
        // bgimage 97/97、fgimage 1793/1793 的裸名→路径映射，直接接上。
        galbox::XP3Archive *arc = galbox::host::InstalledArchive();

        // M56：原生 .ks 走 KagEngine 直接解析，产出和 .scn 同构的 KagScript。
        // 之前 KAG 链路的 getNextTag() 其实从不读剧本（M2e-44/45/49 是往队列里
        // 塞固定假标签的测试桩），所以「第三方 .ks 包能跑」是假象：屏幕上那
        // 唯一一次 drawText 画的是桩里的 "A"。.ks 必须真的解析成节点，才能被
        // 现有的播放器/存档/历史/章节复用。
        bool fromKs = false;
        if (storage.size() > 3) {
            std::string tail = storage.substr(storage.size() - 3);
            for (char &c : tail)
                c = (char)std::tolower(static_cast<unsigned char>(c));
            fromKs = (tail == ".ks");
        }
        galbox::ScnResult r;
        if (fromKs) {
            const std::wstring w = galbox::host::DecodeText(bytes);
            std::string utf8 = WideToUtf8(w.c_str());
            if (!utf8.empty() && (unsigned char)utf8[0] == 0xEF) {
                // 去掉 BOM，parseKag 不认
                if (utf8.size() > 3 && (unsigned char)utf8[1] == 0xBB &&
                    (unsigned char)utf8[2] == 0xBF) utf8 = utf8.substr(3);
            }
            galbox::KagScript ks = galbox::parseKag(utf8);
            r.script = ks;
            r.ok = !ks.nodes.empty();
            r.sceneCount = r.ok ? 1 : 0;
            int texts = 0;
            for (const auto &n2 : ks.nodes)
                if (n2.type == galbox::KagType::Say ||
                    n2.type == galbox::KagType::Narr) ++texts;
            r.textCount = texts;
            if (!r.ok) r.error = "no-tags";
            std::fprintf(stderr,
                         "[host] .ks parsed %s: nodes=%zu labels=%zu texts=%d\n",
                         storage.c_str(), ks.nodes.size(), ks.labels.size(), texts);
        } else {
            r = arc ? galbox::scnToKagScript(bytes, 2,
                      [arc](const std::string &bare) {
                          return arc->resolveResource(bare);
                      })
                    : galbox::scnToKagScript(bytes, 2, nullptr);
        }
        if (!r.ok) {
            gScnPlayError = "scn:" + r.error;
            std::fprintf(stderr, "[host] loadScnScript %s -> %s (%zu bytes)\n",
                         storage.c_str(), r.error.c_str(), bytes.size());
            return false;
        }
        // M6：剧情立绘。Image 节点的 storage 是 ".stand" 名（"ムラサメ.stand"），
        // 而 KAG 的 [fg] 要的是 storage 基名（"fgimage/３ムラサメ/ムラサメa"）。
        // 这一步用 SpriteLoader（和 iOS 侧同一条规则）把两者对上；
        // 对不上就保留原名，让 KAG 侧报缺图，而不是静默丢人。
        if (arc && !fromKs) {
            int imgN = 0, standN = 0;
            std::map<std::string, std::string> lastDress, lastFace;
            for (auto &n : r.script.nodes) {
                if (n.type != galbox::KagType::Image) continue;
                ++imgN;
                // spriteParams 形如 "file|dress|face"；老格式 .scn 的 file 段
                // 可能为空，那时退回 storage 自己的 ".stand" 名。
                std::string sp = n.spriteParams;
                std::vector<std::string> parts;
                if (sp != "hide") {
                    size_t p0 = 0;
                    while (true) {
                        size_t bar = sp.find('|', p0);
                        if (bar == std::string::npos) { parts.push_back(sp.substr(p0)); break; }
                        parts.push_back(sp.substr(p0, bar - p0));
                        p0 = bar + 1;
                    }
                }
                std::string stand;
                if (!parts.empty() && !parts[0].empty()) stand = parts[0];
                else {
                    const std::string &st = n.storage;
                    if (st.size() < 6 || st.compare(st.size() - 6, 6, ".stand") != 0) continue;
                    size_t sl = st.find_last_of("/\\");
                    stand = (sl == std::string::npos) ? st : st.substr(sl + 1);
                }
                // 一律用裸名交给 SpriteLoader（它按 archive 里的 basename 匹配）。
                size_t sl2 = stand.find_last_of("/\\");
                if (sl2 != std::string::npos) stand = stand.substr(sl2 + 1);
                ++standN;
                std::string base, serr;
                if (!galbox::standSpriteBase(*arc, stand, &base, &serr)) {
                    // 夹具只放了 ムラサメ 一套，别的角色的 .stand 解不出来。
                    // 这种节点不能原样往下传：storage 是 "玄十郎.stand"，
                    // 会被 [bg] 当 PNG 去解，刷出一屏 not-png 噪声。丢掉它，
                    // 让剧情继续往下走（真实 archive 里这些角色都在）。
                    std::fprintf(stderr, "[host] standSpriteBase %s -> %s\n",
                                 stand.c_str(), serr.c_str());
                    n.storage.clear();
                    n.spriteParams = "hide";
                    ++gScnSpriteMissing;
                    continue;
                }
                n.storage = base;
                std::string dress = parts.size() > 1 ? parts[1] : "";
                std::string face = parts.size() > 2 ? parts[2] : "";
                // M8：表情差分节点（.scn 里的 [face] 路）只带 .stand 名，
                // 没有 dress/face。这类节点如果按空值输出，会让 KAG 侧退回
                // 「默认服装 + 默认表情」，把上一个表情节点挂好的脸盖掉。
                // 所以按角色记住最近一次的 dress/face，空就沿用。
                if (dress.empty()) {
                    auto it = lastDress.find(stand);
                    if (it != lastDress.end()) dress = it->second;
                }
                if (face.empty()) {
                    auto it = lastFace.find(stand);
                    if (it != lastFace.end()) face = it->second;
                }
                if (!dress.empty()) lastDress[stand] = dress;
                if (!face.empty()) lastFace[stand] = face;
                // M301：站位不能在这一步丢掉。ScnEngine 已经把 xpos/ypos 编进
                // spriteParams 的第 5/6 段，这里原来只回写 dress|face，等于把
                // 两个人的位置信息扔了 —— 屏幕上永远「居中重叠」。
                {
                    std::string pose = parts.size() > 3 ? parts[3] : "";
                    std::string sx   = parts.size() > 4 ? parts[4] : "";
                    std::string sy   = parts.size() > 5 ? parts[5] : "";
                    n.spriteParams = dress + "|" + face + "|" + pose + "|" + sx + "|" + sy;
                }
                ++gScnSprites;
            }
            std::fprintf(stderr, "[host] scn sprites: img=%d stand=%d ok=%d\n",
                         imgN, standN, gScnSprites);
        }
        // M14：整本留一份（__scn_play.ks 仍是完整的，判据和历史路径都靠它），
        // 同时把节点缓存下来供分段进料用。
        gScnNodes = r.script.nodes;
        gScnVisited.assign(gScnNodes.size(), false);
        // M46：把上次读过的位置接回来（同一个剧本才接）。这里是「重新加载
        // 剧本」真正走的那条路 —— 另一处 assign 在 loadScnScript 的 native 里。
        {
            std::vector<unsigned char> vraw;
            std::string verr;
            if (ReadStorageBytes(ScnVisitedFile(storage), vraw, verr) && !vraw.empty())
                ScnVisitedUnpack(std::string(vraw.begin(), vraw.end()));
        }
        gScnLabels.clear();
        for (auto &kv : r.script.labels) gScnLabels[kv.first] = (size_t)kv.second;
        gScnAnchorLabel.clear();
        gScnAnchorBase = 0;
        ScnRebuildLabelList();
        gScnCursor = 0;
        gScnSegCount = 0;
        gScnSegEnds = 0;
        std::string text = galbox::kagScriptToText(r.script);
        if (text.empty()) {
            gScnPlayError = "empty-translation";
            return false;
        }
        if (!galbox::host::WriteTextStorage("__scn_play.ks", text)) {
            gScnPlayError = "write-failed";
            return false;
        }
        ++gScnPlayCount;
        gScnPlayTexts = r.textCount;
        gScnPlayScenes = r.sceneCount;
        gScnPlayStorage = storage;
        gScnPlayError.clear();
        gScnPlayTextLen = (long long)text.size();
        return true;
}

class tTJSNC_GalBoxVisual : public tTJSNativeClass {
public:
    tTJSNC_GalBoxVisual() : tTJSNativeClass(TJS_W("GalBoxVisual")) {
        GbPimgSelfTest();
        TJS_BEGIN_NATIVE_MEMBERS(GalBoxVisual)
        TJS_DECL_EMPTY_FINALIZE_METHOD

        // 分配一个图层 id。骨架在 Layer 构造里调，所以 id 与脚本对象一一对应。
        TJS_BEGIN_NATIVE_METHOD_DECL(allocLayer)
        {
            const int id = gVisual.nextId++;
            gVisual.layers[id] = VisualLayer();
            gVisual.layers[id].id = id;
            gVisual.layers[id].seq = ++gVisual.seq;
            if (result) *result = tTJSVariant((tjs_int)id);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(allocLayer)

        // 几何/可见性同步。参数顺序与骨架 _syncVisual() 固定对应。
        TJS_BEGIN_NATIVE_METHOD_DECL(setLayer)
        {
            if (numparams < 8) return TJS_E_BADPARAMCOUNT;
            if (std::getenv("GALBOX_DBG_LAYER")) {
                for (int i = 0; i < 8; ++i) {
                    int t = (int)param[i]->Type();
                    if (t != tvtInteger && t != tvtReal && t != tvtVoid)
                        std::fprintf(stderr, "[setLayer] arg%d type=%d\n", i, t);
                }
            }
            const int id = (int)param[0]->AsInteger();
            auto it = gVisual.layers.find(id);
            if (it == gVisual.layers.end()) return TJS_E_INVALIDPARAM;
            VisualLayer &L = it->second;
            // M129 诊断：谁在把层清零。-- GALBOX_DBG_LAYER=1 时打印每次同步的
            // 目标值，只看「可见性/不透明度变化」的那几次，否则日志会被几何同步淹掉。
            if (std::getenv("GALBOX_DBG_LAYER")) {
                const int nop = (int)param[6]->AsInteger();
                const int nvis = param[7]->AsInteger() != 0 ? 1 : 0;
                const char *only = std::getenv("GALBOX_DBG_LAYER_ID");
                const bool force = only && std::atoi(only) == id;
                if (force || nop != L.opacity || (nvis != 0) != L.visible)
                    std::fprintf(stderr, "[setLayer] id=%d par=%d op=%d->%d vis=%d->%d\n",
                                 id, (int)param[1]->AsInteger(), L.opacity, nop,
                                 L.visible ? 1 : 0, nvis);
            }
            L.parent = (int)param[1]->AsInteger();
            L.left = (double)param[2]->AsReal();
            L.top = (double)param[3]->AsReal();
            L.width = (double)param[4]->AsReal();
            L.height = (double)param[5]->AsReal();
            L.opacity = (int)param[6]->AsInteger();
            L.visible = param[7]->AsInteger() != 0;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(setLayer)

        // M22：把「换场要用什么过渡」交给平台。宿主只负责传，不做时间轴。
        TJS_BEGIN_NATIVE_METHOD_DECL(setLayerTransition)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            const int id = (int)(*param[0]);
            auto it = gVisual.layers.find(id);
            // M184e：`id < 0` 是**解析层**上报的过渡（`[trans]` 在单页模型里
            // 不跑官方那条前后页链路，但换场参数仍要送给宿主）。它没有具体层，
            // 只记账、不改任何层。真给一个不存在的具体 id 仍然报错，免得
            // 把「层 id 打错」这类真 bug 吞掉。
            if (it == gVisual.layers.end()) {
                if (id >= 0) return TJS_E_INVALIDPARAM;
            } else {
                it->second.transMs = (int)(*param[1]);
                if (numparams >= 3) {
                    ttstr m(*param[2]);
                    it->second.transMethod = WideToUtf8(m.c_str());
                }
            }
            ++gTransReports;
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(setLayerTransition)

        // M4r：清空某个层已有的绘制指令（不清图、不清几何）。
        // KAG 的 MessageLayer 每行开头用「全幅 fillRect 透明」当清屏
        //（MessageLayer.tjs:973），宿主侧 ops 是累积的，不丢旧 op 就会
        // 每拍重绘再堆一份，64 条上限一到开始吞字。
        TJS_BEGIN_NATIVE_METHOD_DECL(clearOps)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            auto it = gVisual.layers.find((int)param[0]->AsInteger());
            if (it != gVisual.layers.end()) {
                it->second.ops.clear();
                // 快照每次都重发 ops，不需要 rev
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(clearOps)

        TJS_BEGIN_NATIVE_METHOD_DECL(removeLayer)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            gVisual.layers.erase((int)param[0]->AsInteger());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(removeLayer)

        TJS_BEGIN_NATIVE_METHOD_DECL(fillRect)
        {
            if (numparams < 7) return TJS_E_BADPARAMCOUNT;
            const int id = (int)param[0]->AsInteger();
            auto it = gVisual.layers.find(id);
            if (it == gVisual.layers.end()) return TJS_E_INVALIDPARAM;
            // 单层指令上限：KAG 的转场/逐帧重绘会大量调用，不设上限会吃满内存。
            if (it->second.ops.size() >= 512) { ++gVisual.droppedOps; return TJS_S_OK; }
            VisualOp op;
            op.kind = 0;
            op.x = (double)param[1]->AsReal();
            op.y = (double)param[2]->AsReal();
            op.w = (double)param[3]->AsReal();
            op.h = (double)param[4]->AsReal();
            op.color = (int)param[5]->AsInteger();
            op.opacity = (int)param[6]->AsInteger();
            it->second.ops.push_back(op);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(fillRect)

        TJS_BEGIN_NATIVE_METHOD_DECL(drawText)
        {
            if (numparams < 5) return TJS_E_BADPARAMCOUNT;
            const int id = (int)param[0]->AsInteger();
            auto it = gVisual.layers.find(id);
            if (it == gVisual.layers.end()) return TJS_E_INVALIDPARAM;
            if (it->second.ops.size() >= 64) { ++gVisual.droppedOps; return TJS_S_OK; }
            VisualOp op;
            op.kind = 1;
            op.x = (double)param[1]->AsReal();
            op.y = (double)param[2]->AsReal();
            // M4q：第 6 参 = KAG 侧 Font.height。**这是排版精度的关键**：
            // 官方 MessageLayer 用 font.height 做字宽/行高，平台侧要按同一个
            // 字号画，否则每个 glyph 的位置是 KAG 算的、字形大小却是猜的，
            // 真实文本会挤在一起或者撑破消息框。
            if (numparams >= 6) op.size = (double)param[5]->AsReal();
            ttstr text(*param[3]);
            op.text = WideToUtf8(text.c_str());
            // M129：这一笔字是否**真的会画出来** —— 层自身可见、不透明，
            // 且父链上没有隐藏层（KAG 的 UI 树全靠父层控制显隐）。
            {
                bool eff = true;
                int cur = id, guard = 0;
                while (cur >= 0 && guard++ < 64) {
                    auto pit = gVisual.layers.find(cur);
                    if (pit == gVisual.layers.end()) break;
                    if (!pit->second.visible || pit->second.opacity <= 0) { eff = false; break; }
                    cur = pit->second.parent;
                }
                if (eff) {
                    ++gTextVisibleNow;
                    if (gTextVisibleNow > gTextVisiblePeak) gTextVisiblePeak = gTextVisibleNow;
                }
            }
            op.color = (int)param[4]->AsInteger();
            // M4y：剧情一次上百句时，每句开头 KAG 都会把整幅清成透明（
            // M4r），所以「峰值 ops」永远只有一句。真正的「播了多少句」要看
            // 这里的换帧次数：该层上一帧已经没有文字了，这一笔就是新的一帧。
            {
                unsigned before = 0;
                for (const auto &o : it->second.ops) if (o.kind == 1) ++before;
                if (before == 0) ++gTextFrames;
            }
            // M24：对话框底板。原版的字是压在一条半透明黑底上的；骨架的消息层
            // 只有字、没有底，真机上就是「白字直接浮在立绘和背景上」，看不清也
            // 不像原版。层尺寸够大（>= 400x60）才当消息框，避免给每个小标签层
            // 都糊一条黑块。每帧清过字之后会自动再补（判「层里没有填充 op」，
            // 不写一次性标志）。
            // M24 修正：KAG 的 message layer 在骨架里的 width/height 是 **0x0**
            // （尺寸由 KAG 自己按 preminaryText 算，从没经过 setPos），所以
            // 「按层尺寸铺底板」永远铺不出来。改成一次性建一条**独立底板层**：
            // 挂在窗口底部、宽度取窗口宽，字画在哪一层就在它下面垫着。
            // 只在真实剧本（sceneplay 装载过 .scn）里建 —— 手工夹具的层数
            // 断言不该被这条视觉修饰改变。
            // clearlayers 会把底板一起清掉 —— 这时要重建（gid 已不在表里）。
            if (gBackdropGid >= 0 && gVisual.layers.find(gBackdropGid) == gVisual.layers.end())
                gBackdropGid = -1;
            if (gBackdropGid < 0 && !gScnNodes.empty()) {
                VisualLayer bd;
                bd.id = gVisual.nextId++;
                bd.parent = -1;
                bd.left = 0;
                bd.top = gVisual.height - 200;
                bd.width = gVisual.width;
                bd.height = 200;
                bd.opacity = 178;
                bd.seq = gVisual.seq++;
                VisualOp fill;
                fill.kind = 0;
                fill.x = 0; fill.y = 0;
                fill.w = bd.width; fill.h = bd.height;
                fill.color = 0x0A0A12;   // 近黑、略偏蓝，和原版对话框一致
                fill.opacity = 178;
                bd.ops.push_back(fill);
                gBackdropGid = bd.id;
                gVisual.layers[bd.id] = bd;
                ++gWindowFills;
            }
            it->second.ops.push_back(op);
            // M15：**谁画字谁负责点亮层**。以前「把消息层点亮」只写在
            // GalBoxTJS2AdvanceTap 里（测试接口），于是自动播放路径
            // （idle pump / kag.process）跑完 181 句，层还是隐藏的 ——
            // 快照里 textVisibleOps=0，真机上就是「看到文字 op、屏幕一片黑」。
            // 骨架的消息层默认 opacity=0，KAG 的 show() 在同步泵里不一定
            // 被调到，所以在落字这一刻兜底点亮。
            if (!it->second.visible || it->second.opacity <= 0) {
                it->second.visible = true;
                it->second.opacity = 255;
            }
            // M34：记 imgW/imgH 而不是 width/height —— KAG 的消息层从没走过
            // setPos，层尺寸恒 0x0（M24 已知），能代表「版面多大」的只有
            // setImageSize 出来的图像尺寸（本作 768x168）。
            gLastTextLayerSize = std::to_string(id) + ":" +
                                 std::to_string(it->second.imgW) + "x" +
                                 std::to_string(it->second.imgH);
            if (std::getenv("GALBOX_TRACE_TEXT")) {
                std::fprintf(stderr, "[text] layer=%d x=%.0f y=%.0f size=%.0f <%s> hex=",
                             id, op.x, op.y, op.size, op.text.c_str());
                for (unsigned char ch : op.text) std::fprintf(stderr, "%02X ", ch);
                std::fprintf(stderr, "\n");
            }
            ++gTextOps;   // M4n：对白上屏的最硬指标
            gLastTextGid = id;
            // M4r：当场量这一帧的字数与行数（ops 顺序即绘制顺序）。
            {
                unsigned n = 0, rows = 1;
                double lastY = 0;
                bool first = true;
                for (std::size_t i = 0; i < it->second.ops.size(); ++i) {
                    const VisualOp &o = it->second.ops[i];
                    if (o.kind != 1) continue;
                    ++n;
                    if (first) { lastY = o.y; first = false; }
                    else if (o.y != lastY) { ++rows; lastY = o.y; }
                }
                if (n > gMaxFrameTextOps) gMaxFrameTextOps = n;
                if (rows > gMaxFrameTextRows) gMaxFrameTextRows = rows;
            }
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(drawText)

        // M30：回想面板的数据源。只暴露「已经完整播过」的句子（当前句还在画，
        // 不算历史），上限 400 行，超出丢最旧的。
        TJS_BEGIN_NATIVE_METHOD_DECL(textLineCount)
        {
            if (result) *result = tTJSVariant((tjs_int)(long long)gScnPlayedLines());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(textLineCount)

        // M45：历史面板要能「点回那一句」，所以行号得能换成节点下标。
        TJS_BEGIN_NATIVE_METHOD_DECL(textLineNode)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            const int i = (int)(tjs_int)(*param[0]);
            if (result) *result = tTJSVariant((tjs_int64)gScnPlayedLineNode(i));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(textLineNode)

        TJS_BEGIN_NATIVE_METHOD_DECL(textLine)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            const int i = (int)(*param[0]);
            const std::string out = gScnPlayedLine(i);
            // ⚠️ 这里必须是 UTF-8 → UTF-16：ttstr(const char*) 按窄串解释，
            // 中文/「」一进来就抛 "Cannot convert given narrow string to wide string"。
            if (result) *result = tTJSVariant(ttstr(Utf8ToWide(out.c_str()).c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(textLine)

        // M3e：从 storage 解码一张 PNG 贴到图层上（背景/立绘第一步）。
        // 返回 1 成功 / 0 失败，失败原因放 gLastImageError 给诊断。
        TJS_BEGIN_NATIVE_METHOD_DECL(decodeImage)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            int gid = (int)(*param[0]);
            std::string storage = WideToUtf8(ttstr(*param[1]).c_str());
            auto it = gVisual.layers.find(gid);
            if (it == gVisual.layers.end()) {
                gLastImageError = "no-layer:" + std::to_string(gid);
                if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            std::vector<unsigned char> bytes;
            std::string err;
            DecodedImage img;
            if (!ReadImageStorageBytes(storage, bytes, err)) {
                ++gImageFailures;
                gLastImageError = "read:" + err + ":" + storage;
                if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            // M9：本作的背景写着 `.png`、内容却是 **RIFF/WEBP**（17 张里 15 张都
            // 这样，只有「画面_黒」是真的 PNG）。按扩展名挑解码器会一路报
            // not-png，画面永远黑着。改成先嗅字节头。
            // M123：JPEG 同理 —— 宿主持有 ImageIO，没必要自带解码器；
            // 只要读得出画布尺寸，就把原始字节交给平台（和 WebP 块同一条通路）。
            // M129k：pimg（PSB）容器 —— 事件 CG / PSD UI 的打包格式。
            // 真实资产不会直接给 WEBP，而是一个几十块的容器；不解它，
            // 事件场景就是黑屏。
            if (bytes.size() >= 44 && bytes[0] == 'P' && bytes[1] == 'S' &&
                bytes[2] == 'B') {
                std::vector<unsigned char> picked;
                int pw = 0, ph = 0;
                std::string perr;
                if (!PimgPickImage(bytes, &picked, &pw, &ph, &perr)) {
                    ++gImageFailures;
                    gLastImageError = perr + ":" + storage;
                    if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                    if (result) *result = tTJSVariant((tjs_int)0);
                    return TJS_S_OK;
                }
                if (pw <= 0 || ph <= 0) { int ww = 0, hh = 0; WebpCanvasSize(picked, &ww, &hh); pw = ww; ph = hh; }
                VisualLayer &L = it->second;
                L.imgW = pw;
                L.imgH = ph;
                L.imagePath = storage;
                L.image.clear();
                L.imageB64.clear();
                L.webpB64 = Base64Encode(picked.data(), picked.size());
                ++L.imageRev;
                ++gImagesDecoded;
                ++gPimgBlocksUsed;
                gLastImageError.clear();
                if (result) *result = tTJSVariant((tjs_int)1);
                return TJS_S_OK;
            }
            bool isJpeg = bytes.size() >= 4 && bytes[0] == 0xFF && bytes[1] == 0xD8;
            if (bytes.size() >= 16 && std::memcmp(bytes.data(), "RIFF", 4) == 0) {
                int ww = 0, hh = 0;
                if (!WebpCanvasSize(bytes, &ww, &hh)) {
                    ++gImageFailures;
                    gLastImageError = "webp:bad-header:" + storage;
                    if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                    if (result) *result = tTJSVariant((tjs_int)0);
                    return TJS_S_OK;
                }
                VisualLayer &L = it->second;
                L.imgW = ww;
                L.imgH = hh;
                L.imagePath = storage;
                L.image.clear();
                L.imageB64.clear();
                L.webpB64 = Base64Encode(bytes.data(), bytes.size());
                ++L.imageRev;
                ++gImagesDecoded;
                gLastImageError.clear();
                if (result) *result = tTJSVariant((tjs_int)1);
                return TJS_S_OK;
            }
            if (isJpeg) {
                int ww = 0, hh = 0;
                if (!JpegCanvasSize(bytes, &ww, &hh)) {
                    ++gImageFailures;
                    gLastImageError = "jpeg:bad-header:" + storage;
                    if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                    if (result) *result = tTJSVariant((tjs_int)0);
                    return TJS_S_OK;
                }
                VisualLayer &L = it->second;
                L.imgW = ww;
                L.imgH = hh;
                L.imagePath = storage;
                L.image.clear();
                L.imageB64.clear();
                L.webpB64 = Base64Encode(bytes.data(), bytes.size());
                ++L.imageRev;
                ++gImagesDecoded;
                gLastImageError.clear();
                if (result) *result = tTJSVariant((tjs_int)1);
                return TJS_S_OK;
            }
            // M123：TLG（TLG5/TLG6/TLG0 容器）是 Kirikiri 生态最常见的美术格式，
            // galgame 资源站的「模拟器版」包里立绘/背景基本都是 .tlg。原版靠
            // tvpgl 原生解码，我们这边必须自带一份，否则画面永远是空的。
            if (TlgIsTlg(bytes.data(), bytes.size())) {
                int tw = 0, th = 0;
                std::string terr;
                img.ok = TlgDecode(bytes, img.rgba, &tw, &th, &terr);
                img.w = tw;
                img.h = th;
                if (!img.ok) img.err = "tlg:" + terr;
            } else {
                img = DecodePNG(bytes);
            }
            if (!img.ok) {
                ++gImageFailures;
                gLastImageError = "decode:" + img.err + ":" + storage;
                if (gLastImageFailReason.empty()) gLastImageFailReason = gLastImageError;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            VisualLayer &L = it->second;
            L.imgW = img.w;
            L.imgH = img.h;
            L.imagePath = storage;
            L.image.swap(img.rgba);
            ++L.imageRev;
            L.imageB64.clear();
            // M3g：只在换图时编码一次；快照直接复用。
            if ((long long)L.imgW * (long long)L.imgH <= 4096LL * 4096LL)
                L.imageB64 = Base64Encode(L.image.data(), L.image.size());
            ++gImagesDecoded;
            gLastImageError.clear();
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(decodeImage)

        // M4k：pimg 结构探针。返回 JSON：{"names":[..],"blocks":[{i,size,w,h}]}
        TJS_BEGIN_NATIVE_METHOD_DECL(pimgInfo)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                gLastImageError = "read:" + err + ":" + storage;
                if (result) *result = tTJSVariant(ttstr(""));
                return TJS_S_OK;
            }
            std::vector<std::string> names;
            std::vector<PimgBlock> blocks;
            if (!ParsePimg(bytes, &names, &blocks)) {
                gLastImageError = "pimg:not-container:" + storage;
                if (result) *result = tTJSVariant(ttstr(""));
                return TJS_S_OK;
            }
            gPimgNames = (int)names.size();
            gPimgBlocksSeen = (int)blocks.size();
            std::string js = "{\"names\":";
            js += std::to_string(names.size());
            js += ",\"blocks\":[";
            for (size_t k = 0; k < blocks.size(); ++k) {
                if (k) js += ",";
                js += "{\"i\":" + std::to_string((int)k);
                js += ",\"size\":" + std::to_string(blocks[k].size);
                js += ",\"w\":" + std::to_string(blocks[k].w);
                js += ",\"h\":" + std::to_string(blocks[k].h);
                js += "}";
            }
            js += "]}";
            if (result) *result = tTJSVariant(ttstr(js.c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(pimgInfo)

        // M254：把 pimg 的 UI 图层树交给脚本层 —— 数组，每项一个字典：
        //   n=名字 l/t=左上 w/h=尺寸 v=可见 b=像素块号 lt=层类型
        // 标题页就靠这份数据把游戏自己的按钮摆回原位（不自己编坐标）。
        TJS_BEGIN_NATIVE_METHOD_DECL(pimgUi)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            std::vector<PsbUiLayer> ls;
            if (!ParsePimgUi(bytes, &ls)) {
                if (result) *result = tTJSVariant((tjs_int)-2);
                return TJS_S_OK;
            }
            iTJSDispatch2 *arr = TJSCreateArrayObject();
            for (size_t k = 0; k < ls.size(); ++k) {
                iTJSDispatch2 *d = TJSCreateDictionaryObject();
                auto putInt = [&](const char *key, tjs_int v) {
                    tTJSVariant tv(v);
                    d->PropSet(TJS_MEMBERENSURE, ttstr(key).c_str(), NULL, &tv, d);
                };
                tTJSVariant nv(ttstr(ls[k].name.c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("n"), NULL, &nv, d);
                putInt("l", (tjs_int)ls[k].left);
                putInt("t", (tjs_int)ls[k].top);
                putInt("w", (tjs_int)ls[k].w);
                putInt("h", (tjs_int)ls[k].h);
                putInt("v", (tjs_int)ls[k].visible);
                putInt("lt", (tjs_int)ls[k].layerType);
                putInt("b", (tjs_int)ls[k].block);
                tTJSVariant item(d, d);
                arr->PropSetByNum(TJS_MEMBERENSURE, (tjs_int)k, &item, arr);
                d->Release();
            }
            if (result) *result = tTJSVariant(arr, arr);
            arr->Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(pimgUi)

        // M262：**场景链**。真 KAGEX 的剧情不是一本剧本跑到底：`.scn` 里
        // 每个 chunk 以 `[jump target=*dummyN]` 收尾，然后由
        // `scn/scenelist.scn` 的 `list` 决定下一段（storage + target）。
        // 我们原来只 `_scnSegEnd=1` 收尾，实测正文跑到第 108 句（001 的
        // `*dummy5`）就永久停住 —— 画面还在、点也没反应。
        // 这里把 scenelist 解析成数组返回给 TJS 侧做「下一本」。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnFlow)
        {
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes("scn/scenelist.scn", bytes, err)) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            PsbNode root;
            if (!PsbParseRoot(bytes, &root)) {
                if (result) *result = tTJSVariant((tjs_int)-2);
                return TJS_S_OK;
            }
            const PsbNode *list = PsbFind(root, "list");
            if (!list || list->kind != 4) {
                if (result) *result = tTJSVariant((tjs_int)-3);
                return TJS_S_OK;
            }
            iTJSDispatch2 *arr = TJSCreateArrayObject();
            tjs_int n = 0;
            for (size_t k = 0; k < list->arr.size(); ++k) {
                const PsbNode &e = list->arr[k];
                std::string st = PsbStr(e, "storage");
                std::string tg = PsbStr(e, "target");
                if (st.empty()) continue;
                iTJSDispatch2 *d = TJSCreateDictionaryObject();
                // ⚠️ 必须经 Utf8ToWide：`ttstr(const char*)` 走的是本地
                // 代码页（shift-jis），遇到「001・アーサー王」这种 CJK 会抛
                // 「Cannot convert given narrow string to wide string」。
                tTJSVariant sv(ttstr(Utf8ToWide(st.c_str()).c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("storage"), NULL, &sv, d);
                tTJSVariant tv(ttstr(Utf8ToWide(tg.c_str()).c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("target"), NULL, &tv, d);
                std::string ti = PsbStr(e, "title");
                tTJSVariant iv(ttstr(Utf8ToWide(ti.c_str()).c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("title"), NULL, &iv, d);
                tTJSVariant item(d, d);
                arr->PropSetByNum(TJS_MEMBERENSURE, n++, &item, arr);
                d->Release();
            }
            if (result) *result = tTJSVariant(arr, arr);
            arr->Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnFlow)
        // M295：包里**没有** `scn/scenelist.scn` 时（切片、用户自己拖进来的
        // 目录包经常没有），章节回览不能一开就说 "chap:no list"。这里直接把
        // 归档里真实存在的 `scn/*.scn` 列出来 —— 与「只列包里真有的章」同一条
        // 原则，数据来源从 scenelist 换成目录本身。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnFiles)
        {
            galbox::XP3Archive *arc = galbox::host::InstalledArchive();
            std::vector<std::string> names;
            if (arc) {
                for (const auto &e : arc->entries()) {
                    std::string n = e.name;
                    for (auto &c : n) if (c == '\\') c = '/';
                    if (n.size() < 8) continue;
                    if (n.compare(0, 4, "scn/") != 0) continue;
                    if (n.size() < 4 || n.compare(n.size() - 4, 4, ".scn") != 0) continue;
                    names.push_back(n);
                }
            }
            std::sort(names.begin(), names.end());
            iTJSDispatch2 *arr = TJSCreateArrayObject();
            tjs_int cnt = 0;
            for (const auto &n : names) {
                iTJSDispatch2 *d = TJSCreateDictionaryObject();
                tTJSVariant sv(ttstr(Utf8ToWide(n.c_str()).c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("storage"), NULL, &sv, d);
                std::string base = n.substr(4, n.size() - 8);
                tTJSVariant tv(ttstr(Utf8ToWide(base.c_str()).c_str()));
                d->PropSet(TJS_MEMBERENSURE, TJS_W("title"), NULL, &tv, d);
                tTJSVariant item(d, d);
                arr->PropSetByNum(TJS_MEMBERENSURE, cnt++, &item, arr);
                d->Release();
            }
            if (result) *result = tTJSVariant(arr, arr);
            arr->Release();
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnFiles)


        // M4k：把 pimg 里第 index 个 WebP 块挂到图层上（不解码，只透传字节）。

        TJS_BEGIN_NATIVE_METHOD_DECL(loadPimg)
        {
            if (numparams < 3) return TJS_E_BADPARAMCOUNT;
            int gid = (int)(*param[0]);
            std::string storage = WideToUtf8(ttstr(*param[1]).c_str());
            int index = (int)(*param[2]);
            auto it = gVisual.layers.find(gid);
            if (it == gVisual.layers.end()) {
                gLastImageError = "no-layer:" + std::to_string(gid);
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            VisualLayer &L = it->second;
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                ++gImageFailures;
                gLastImageError = "read:" + err + ":" + storage;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            std::vector<std::string> names;
            std::vector<PimgBlock> blocks;
            if (!ParsePimg(bytes, &names, &blocks) || blocks.empty()) {
                ++gImageFailures;
                gLastImageError = "pimg:no-blocks:" + storage;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            if (index < 0) {
                // M4l：-1 = 面积最大块（标题背景板 1961x1198）；
                // M4m：-2 = 面积次大块 —— 真实容器的排布是
                //   8 按钮(164x54…313x56) < @logo(442x188) < @bg(1961x1198)，
                // 所以「第二大」正好是 logo，不需要名字表映射。
                long best = -1, second = -1, bestArea = -1, secondArea = -1;
                for (size_t k = 0; k < blocks.size(); ++k) {
                    long area = (long)blocks[k].w * (long)blocks[k].h;
                    if (area > bestArea) {
                        second = best; secondArea = bestArea;
                        best = (long)k; bestArea = area;
                    } else if (area > secondArea) {
                        second = (long)k; secondArea = area;
                    }
                }
                index = (int)((index == -2 && second >= 0) ? second : best);
            }
            if (index < 0 || index >= (int)blocks.size()) {
                ++gImageFailures;
                gLastImageError = "pimg:index:" + std::to_string(index) + ":" + storage;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            const PimgBlock &blk = blocks[index];
            std::vector<unsigned char> chunk(
                bytes.begin() + blk.off, bytes.begin() + blk.off + blk.size);
            L.image.clear();
            L.webpB64 = Base64Encode(chunk.data(), chunk.size());
            L.imgW = blk.w;
            L.imgH = blk.h;
            L.imagePath = storage + "#" + std::to_string(index);
            L.pimgBlock = index;
            ++L.imageRev;
            ++gImagesDecoded;
            ++gPimgBlocksUsed;
            gLastImageError.clear();
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadPimg)

        // M28：事件 CG 差分背景的名字解析。
        //   `.scn` 写 "ev302aa"，archive 里只有 "evimage/ev302a.pimg"，
        //   而这份 pimg 的**名字表**是 Aa/Ab/Ac/Ad/Ae/Af，和块一一对应。
        //   返回 "evimage/ev302a.pimg|3"（块号），查不到返回空串。
        //   走这条路的前提是不存在同名图片：普通背景（"朝武_自室m"）在这里
        //   什么也查不到，只多花一次查表。
        TJS_BEGIN_NATIVE_METHOD_DECL(bgPimgBlock)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string name = WideToUtf8(ttstr(*param[0]).c_str());
            std::string out;
            ++gBgPimgTries;
            galbox::XP3Archive *arc = galbox::host::InstalledArchive();
            // 真实 .scn 里这两条路都会出现：未解析的图鉴名 "ev302aa"，
            // 或已经换成 archive 路径的 "bgimage/ev302aa.png"。
            {
                size_t sl = name.find_last_of("/\\");
                if (sl != std::string::npos) name = name.substr(sl + 1);
                size_t dot = name.find_last_of('.');
                if (dot != std::string::npos && dot + 1 < name.size())
                    name = name.substr(0, dot);
            }
            if (arc && name.size() >= 2) {
                const char last = name.back();
                const bool alpha = (last >= 'a' && last <= 'z') ||
                                   (last >= 'A' && last <= 'Z');
                if (alpha) {
                    const std::string base = name.substr(0, name.size() - 1);
                    static const char *kDirs[] = {
                        "evimage/", "bgimage/", "image/", "evimage2/", "bgimage2/"};
                    for (const char *d : kDirs) {
                        const std::string path = arc->resolveResource(
                            std::string(d) + base + ".pimg");
                        if (path.empty()) continue;
                        std::vector<unsigned char> bytes;
                        std::string err;
                        if (!arc->read(path, bytes, &err)) continue;
                        std::vector<std::string> names;
                        std::vector<PimgBlock> blocks;
                        if (!ParsePimg(bytes, &names, &blocks) || blocks.empty())
                            continue;
                        const char want = (char)toupper((unsigned char)last);
                        int idx = -1;
                        for (size_t k = 0; k < names.size(); ++k) {
                            if (names[k].empty()) continue;
                            if ((char)toupper((unsigned char)names[k].back()) == want) {
                                idx = (int)k;
                                break;
                            }
                        }
                        // 名字表缺项时退回「后缀在字母表里的序号」，但只在
                        // 块数够的情况下 —— 否则会挂出一张不相干的图。
                        if (idx < 0 && (int)blocks.size() > (last - 'a') &&
                            last >= 'a' && last <= 'z')
                            idx = (int)(last - 'a');
                        if (idx >= 0 && idx < (int)blocks.size() &&
                            blocks[(size_t)idx].w > 0 && blocks[(size_t)idx].h > 0) {
                            out = path + "|" + std::to_string(idx);
                            ++gBgPimgHits;
                            gLastBgPimg = name + "=" + out;
                            break;
                        }
                    }
                }
            }
            if (result) *result = tTJSVariant(ttstr(out.c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(bgPimgBlock)

        // M4v：把任意一份 WebP storage 直接铺到某个层上（真实立绘的每一层
        // 就是一张 WebP —— 见上面的 WebpCanvasSize 注释）。
        // M57：兼容模式（启动器统一运行时）开关，供 TJS 骨架判断要不要打开
        // 真剧本解析。放在 GalBoxVisual 上是因为骨架在构造期就能读到它，
        // 不需要额外的全局变量握手。
        TJS_BEGIN_NATIVE_METHOD_DECL(ignoreGameSystem)
        {
            if (result)
                *result = tTJSVariant((tjs_int)(galbox::host::IgnoreGameSystem() ? 1 : 0));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(ignoreGameSystem)

        TJS_BEGIN_NATIVE_METHOD_DECL(loadScnScript)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            const bool ok = LoadScnIntoCache(storage);
            if (result) *result = tTJSVariant((tjs_int)(ok ? gScnPlayTextLen : -1));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadScnScript)

        // M14：取一段（默认 1 句）写到 __scn_seg.ks。返回写出的字节数，
        // 0 = 剧本已经播完，-1 = 还没有解析过剧本。
        // M26：把一本**普通 KAG 剧本（.ks）**也导进同一条分段播放链。
        // 选项菜单要在真 .ks 上验（.scn 的选项在场景里，scn005 没有），
        // 而这条链需要节点表 + 标签表；parseKag 正好给这两样。
        TJS_BEGIN_NATIVE_METHOD_DECL(loadKagScriptSeg)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr st(*param[0]);
            const std::string storage = WideToUtf8(st.c_str());
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                gScnPlayError = "read:" + err + ":" + storage;
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            if (bytes.empty()) {
                gScnPlayError = "empty-bytes:" + storage;
                if (result) *result = tTJSVariant((tjs_int)-4);
                return TJS_S_OK;
            }
            const std::wstring w = galbox::host::DecodeText(bytes);
            const std::string u8 = WideToUtf8(w.c_str());
            std::fprintf(stderr, "[host] loadKagScriptSeg %s bytes=%zu\n",
                         storage.c_str(), bytes.size());
            galbox::KagScript sc = galbox::parseKag(u8);
            // parseKag 的属性解析器不认 [select] 的无名参数（实测 options=0），
            // 所以选项按**文档顺序**用原文切出来的组补回去。
            if (!sc.nodes.empty()) {
                std::vector<std::vector<std::string>> groups;
                CollectSelectGroups(w, groups);
                size_t gi = 0;
                for (auto &n : sc.nodes) {
                    if (n.type != galbox::KagType::Choice) continue;
                    if (gi >= groups.size()) break;
                    const auto &g = groups[gi++];
                    n.options.clear();
                    for (size_t k = 0; k + 1 < g.size(); k += 2)
                        n.options.push_back({g[k], g[k + 1]});
                }
            }
            if (sc.nodes.empty()) {
                gScnPlayError = "parse-empty:" + storage;
                if (result) *result = tTJSVariant((tjs_int)-2);
                return TJS_S_OK;
            }
            gScnNodes = sc.nodes;
            gScnVisited.assign(gScnNodes.size(), false);
            // M46：把上次读过的位置接回来（同一个剧本才接）。
            {
                std::vector<unsigned char> vraw;
                std::string verr;
                if (ReadStorageBytes(ScnVisitedFile(storage), vraw, verr) && !vraw.empty())
                    ScnVisitedUnpack(std::string(vraw.begin(), vraw.end()));
            }
            gScnLabels.clear();
            for (auto &kv : sc.labels) gScnLabels[kv.first] = (size_t)kv.second;
            ScnRebuildLabelList();
            gScnCursor = 0;
            gScnSegCount = 0;
            gScnSegEnds = 0;
            gScnPlayStorage = storage;
            gScnPlayError.clear();
            if (result) *result = tTJSVariant((tjs_int)(long long)sc.nodes.size());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadKagScriptSeg)

        TJS_BEGIN_NATIVE_METHOD_DECL(loadScnScriptSeg)
        {
            const int want = (numparams >= 1) ? (int)(*param[0]) : 1;
            if (gScnNodes.empty()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            if (gScnCursor >= gScnNodes.size()) {
                ++gScnSegEnds;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            size_t i = gScnCursor;
            int said = 0;
            int jumps = 0;
            // M282：`[jump target=*label]` 必须**跟到标签**，不能当成「本段结束」。
            // 真包每章内部大量用 jump 做分支收束（诊断里 `jp=..,label:*dummy5`），
            // 以前一跳就把整章收掉 → 表现为「剧情突然回到本章开头重播、进度倒退」。
            // 现在同文件内解析到标签，续着往下收对白；跨文件跳转仍按结束处理（
            // 交给 _scnFlowNext 换本）。单次调用最多跟 64 跳，防死循环。
            while (i < gScnNodes.size()) {
                const auto t = gScnNodes[i].type;
                if (t == galbox::KagType::Jump) {
                    if (!gScnNodes[i].callStorage.empty()) { i = gScnNodes.size(); break; }
                    const std::string tgt0 = gScnNodes[i].target;
                    std::string tgt = tgt0;
                    if (!tgt.empty() && tgt[0] == '*') tgt = tgt.substr(1);
                    auto it = gScnLabels.find(tgt);
                    if (it == gScnLabels.end()) it = gScnLabels.find(tgt0);
                    if (it == gScnLabels.end() || ++jumps > 64) { i = gScnNodes.size(); break; }
                    if (said > 0) break;              // 本段已有对白：跳转留给下一段
                    gScnAnchorLabel = tgt;
                    gScnAnchorBase = it->second + 1;
                    i = it->second + 1;               // 跨过 label 节点自身
                    continue;
                }
                // M26：选项单独成段。菜单要停下来等点击，跟对白混在一段里
                // 会被同一次 process 一路推过去（选项还没画就被下一句覆盖）。
                if (t == galbox::KagType::Choice) {
                    if (i == gScnCursor) ++i;
                    break;
                }
                const bool isText = (t == galbox::KagType::Say ||
                                     t == galbox::KagType::Narr);
                ++i;
                if (isText) {
                    ++said;
                    if (said >= (want <= 0 ? 1 : want)) break;
                }
            }
            // M129f：**先看这一段到底有没有对白，再决定清不清屏**。
            // 上一版是先无条件清，于是「有对白的段」后面跟一个没对白的段
            // （`[s]` / jump / 章节尾）时，最后那一帧的字被清掉就再也不回来 ——
            // 真包跑完 194 段、193 句都画过，快照里 lastText 却是空。
            bool willSay = false;
            for (std::size_t k = gScnCursor; k < i; ++k) {
                const auto tk = gScnNodes[k].type;
                if (tk == galbox::KagType::Say || tk == galbox::KagType::Narr) { willSay = true; break; }
            }
            // M16：一段一句，段与段之间必须**清掉上一段的字**。KAG 自己的
            // 清屏是每行开头的全幅 fillRect，而每段都是一次新的 process，
            // 那条 fillRect 不一定先到 —— 结果 69 句被追加到上一句后面，
            // 屏幕上叠成一坨（textFrames 112 < 181 句正是这么来的）。
            if (gScnSegCount > 0 && willSay) {
                // 清**所有**还在显示文字的层：KAG 的对白和旁白可能落在不同
                // 的消息层上（只清 gLastTextGid 那一层，另一层的字会一直
                // 叠着，54 句没换帧就是这么漏的）。
                for (auto &kv : gVisual.layers) {
                    VisualLayer &L = kv.second;
                    bool hadText = false;
                    for (const auto &o : L.ops) if (o.kind == 1) { hadText = true; break; }
                    if (hadText) { L.ops.clear(); ++L.imageRev; }
                }
            }
            galbox::KagScript sub;
            sub.nodes.assign(gScnNodes.begin() + gScnCursor,
                             gScnNodes.begin() + i);
            gScnCursor = i;
            // M129f：**正文不再喂给 KAG**。理由是两个层面的实测：
            //   1) KAGEX 的消息层在这套骨架上跑不出字（LineModeEx 会去读
            //      `delayrun` / `notext` / `same` / `name` 这些没有的成员，
            //      每撞一个就 throw，屏幕上弹「致命的なエラー」）；
            //   2) 正文已经由 GbRenderDialogue 直接画到消息层上（看得见）。
            // 所以这里只把「画面/音频/跳转」这些标签喂进去，把 Say/Narr 剔掉，
            // 既避免 KAG 走那条没跑通的分词链，也不影响出图出声。
            galbox::KagScript subK = sub;
            subK.nodes.clear();
            for (const auto &n3 : sub.nodes) {
                if (n3.type == galbox::KagType::Say || n3.type == galbox::KagType::Narr)
                    continue;
                subK.nodes.push_back(n3);
            }
            std::string text = galbox::kagScriptToText(subK);
            if (text.empty()) {
                // 一句话的段（只有 Say/Narr）也要返回 >0：解析器把 0 当「剧本
                // 播完」，会把整条播放链收掉。
                text = "; (dialogue rendered by host)\n";
            }
            if (text.empty()) {
                ++gScnSegEnds;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            if (std::getenv("GALBOX_SEG_DUMP")) {
                int ln = 0; std::size_t st = 0;
                while (st <= text.size()) {
                    std::size_t nl = text.find('\n', st);
                    if (nl == std::string::npos) break;
                    std::fprintf(stderr, "[seg%lld:%d] %s\n", (long long)gScnSegCount,
                                 ++ln, text.substr(st, nl - st).c_str());
                    st = nl + 1;
                }
            }
            if (!galbox::host::WriteTextStorage("__scn_seg.ks", text)) {
                gScnPlayError = "seg-write-failed";
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            ++gScnSegCount;
            if (gScnSegCount <= 3 || gScnSegCount % 20 == 0)
                std::fprintf(stderr, "[host] scn seg %lld: cursor=%zu nodes=%zu bytes=%zu\n",
                             gScnSegCount, i, gScnNodes.size(), text.size());
            // M129f：宿主侧对白兜底渲染 —— 这一段的正文已经确定（就是 sub 里
            // 那句 Say/Narr），直接画到消息层上。KAGEX 的 MessageLayer 状态机
            // 在骨架上还跑不出字，但对白必须看得见。
            for (const auto &n2 : sub.nodes) {
                if (n2.type == galbox::KagType::Say || n2.type == galbox::KagType::Narr) {
                    GbRenderDialogue(n2.who, n2.text);
                    break;
                }
            }
            if (result) *result = tTJSVariant((tjs_int)text.size());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadScnScriptSeg)

        // M293：读档落点。游标是「下一段起点」，`_scnBegin` 会先把第 0 段
        // 画到屏幕上；光标虽然拨回去了，屏幕还停在章节开头那句 —— 玩家看到
        // 的就是「读档差好几句」。这里按游标倒查最后一句对白并直接重画，
        // 让屏幕内容和游标严格对齐。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnRestoreLine)
        {
            if (gScnNodes.empty() || gScnCursor == 0) {
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            size_t k = (gScnCursor > gScnNodes.size()) ? gScnNodes.size() : gScnCursor;
            while (k > 0) {
                --k;
                const auto &n = gScnNodes[k];
                if (n.type == galbox::KagType::Say || n.type == galbox::KagType::Narr) {
                    if (std::getenv("GALBOX_LINE_DEBUG"))
                        std::fprintf(stderr, "[restore] cursor=%zu back=%zu who=%s text=%s\n",
                                     gScnCursor, k, n.who.c_str(), n.text.c_str());
                    GbRenderDialogue(n.who, n.text);
                    if (result) *result = tTJSVariant((tjs_int)1);
                    return TJS_S_OK;
                }
            }
            if (result) *result = tTJSVariant((tjs_int)0);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnRestoreLine)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSpriteCount)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnSprites);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSpriteCount)

        // M21：剧情进度存档。玩家退游戏再进来，要从「刚才那一句」继续，
        // 而不是从头再播 181 句。
        TJS_BEGIN_NATIVE_METHOD_DECL(saveScnProgress)
        {
            if (gScnPlayStorage.empty() || gScnNodes.empty()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            const long long rel = (gScnCursor >= gScnAnchorBase)
                                  ? (long long)(gScnCursor - gScnAnchorBase) : -1;
            std::string body = gScnPlayStorage + "\n" +
                               std::to_string((long long)gScnCursor) + "\n" +
                               gScnAnchorLabel + "\n" +
                               std::to_string(rel) + "\n";
            if (!galbox::host::WriteTextStorage(ScnSlotFile(slot), body)) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            // M46：顺手把已读记录落盘（和存档同一个时机，不额外加 IO）。
            if (!gScnPlayStorage.empty())
                galbox::host::WriteTextStorage(ScnVisitedFile(gScnPlayStorage), ScnVisitedPack());
            // M37：顺手写一份 meta。失败不影响存档本身 —— 槽位面板顶多显示「（已存档）」。
            {
                const int lines = (int)gScnPlayedLines();
                std::string tail;
                if (lines > 0) tail = gScnPlayedLine(lines - 1);
                const std::string meta = ScnNowStamp() + "\n" + tail + "\n" +
                                         std::to_string((long long)gScnCursor) + "\n" +
                                         gBgShown + "\n" + gBgmShown + "\n" +
                                         gFgSlotShown[0] + "#" + gFgSlotShown[1] +
                                         "#" + gFgSlotShown[2] + "\n";
                galbox::host::WriteTextStorage(ScnSlotMetaFile(slot), meta);
                gLastSlotMeta = ScnNowStamp() + "|" + tail;
            }
            ++gScnSaves;
            if (slot != 0) ++gScnSlotSaves;
            gScnSaveCursor = (long long)gScnCursor;
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(saveScnProgress)

        // M23：标题页要不要画「继续游戏」取决于有没有存档。
        TJS_BEGIN_NATIVE_METHOD_DECL(hasScnSave)
        {
            std::vector<unsigned char> raw;
            std::string err;
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            const bool okRead = ReadStorageBytes(ScnSlotFile(slot), raw, err);
            if (result) *result = tTJSVariant((tjs_int)((okRead && !raw.empty()) ? 1 : 0));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(hasScnSave)

        // M37：槽位面板要显示「什么时候存的、存到哪一句」。
        // 宁可多开两个出口，也不让 TJS 侧去切字符串 —— 那边没有 split。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnSlotMeta)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            std::vector<unsigned char> raw;
            std::string err;
            std::string out;
            if (ReadStorageBytes(ScnSlotMetaFile(slot), raw, err) && !raw.empty()) {
                std::string text(raw.begin(), raw.end());
                size_t p1 = text.find('\n');
                size_t p2 = (p1 == std::string::npos) ? std::string::npos : text.find('\n', p1 + 1);
                const std::string stamp = (p1 == std::string::npos) ? text : text.substr(0, p1);
                std::string line;
                if (p1 != std::string::npos && p2 != std::string::npos)
                    line = text.substr(p1 + 1, p2 - p1 - 1);
                out = stamp + "|" + line;
            }
            if (result) *result = tTJSVariant(Utf8ToWide(out.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSlotMeta)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSlotStamp)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            std::string stamp, line;
            ScnSlotMetaParts(slot, stamp, line);
            if (result) *result = tTJSVariant(Utf8ToWide(stamp.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSlotStamp)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSlotLabel)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            std::string stamp, line;
            ScnSlotMetaParts(slot, stamp, line);
            if (result) *result = tTJSVariant(Utf8ToWide(line.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSlotLabel)

        // M38：自动模式的节拍。宿主没有自己的时钟，用 steady_clock 的毫秒，
        // 单调递增、不受玩家改系统时间影响。
        // M41：游标之后第一句对白是不是没读过。快进用它决定「该不该停」。
        // M46：把当前剧本从头重新加载一次 —— 等价于「关掉 App 再进来」。
        // 已读表从这里验证：reload 之后 nextUnreadNode 还必须认得之前读过的。
        // M46：判据用 —— 看一眼「现在要落盘的已读区间」长什么样。
        TJS_BEGIN_NATIVE_METHOD_DECL(visitedPack)
        {
            const std::string out = ScnVisitedPack();
            std::printf("[m2h] visited pack (%zu bytes): %.120s\n", out.size(), out.c_str());
            if (result) *result = tTJSVariant(Utf8ToWide(out.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(visitedPack)

        // M46：判据用 —— 文件里到底存了什么。
        TJS_BEGIN_NATIVE_METHOD_DECL(visitedFileText)
        {
            std::vector<unsigned char> raw;
            std::string err;
            std::string out;
            if (ReadStorageBytes(ScnVisitedFile(gScnPlayStorage), raw, err))
                out.assign(raw.begin(), raw.end());
            std::printf("[m2h] visited file (%s) %zu bytes: %.120s\n",
                        ScnVisitedFile(gScnPlayStorage).c_str(), out.size(), out.c_str());
            if (result) *result = tTJSVariant(Utf8ToWide(out.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(visitedFileText)

        // M46：判据用的「忘光」开关 —— 已读表按剧本共享，同一进程里
        // 前一个 case 写下的东西会污染后一个 case。
        TJS_BEGIN_NATIVE_METHOD_DECL(clearVisited)
        {
            gScnVisited.assign(gScnNodes.size(), false);
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(clearVisited)

        TJS_BEGIN_NATIVE_METHOD_DECL(reloadScn)
        {
            if (gScnPlayStorage.empty()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            const bool ok = LoadScnIntoCache(gScnPlayStorage);
            gScnCursor = 0;
            gScnSegCount = 0;
            gScnSegEnds = 0;
            if (result) *result = tTJSVariant((tjs_int)(ok ? 1 : 0));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(reloadScn)

        TJS_BEGIN_NATIVE_METHOD_DECL(nextUnreadNode)
        {
            long long out = -1;
            for (size_t i = (size_t)(gScnCursor < 0 ? 0 : gScnCursor);
                 i < gScnNodes.size(); ++i) {
                if (!gScnIsLine(gScnNodes[i])) continue;
                if (i < gScnVisited.size() && gScnVisited[i]) continue;
                out = (long long)i;
                break;
            }
            if (result) *result = tTJSVariant((tjs_int64)out);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(nextUnreadNode)

        // M41：把「读到这里为止」记下来。快进时**不**调用 —— 跳过去的
        // 不能算读过，否则下一次 Ctrl 会一路吞到底。
        TJS_BEGIN_NATIVE_METHOD_DECL(markVisitedTo)
        {
            int upto = (int)(tjs_int)gScnCursor;
            if (numparams >= 1) upto = (int)(tjs_int)(*param[0]);
            if (gScnVisited.size() < gScnNodes.size())
                gScnVisited.resize(gScnNodes.size(), false);
            const size_t lim = (size_t)(upto < 0 ? 0 : upto);
            if (getenv("GALBOX_DBG_VISIT"))
                std::fprintf(stderr, "[visit] mark upto=%d size=%zu\n", upto,
                             gScnVisited.size());
            for (size_t i = 0; i < lim && i < gScnVisited.size(); ++i)
                gScnVisited[i] = true;
            if (result) *result = tTJSVariant((tjs_int)((long long)lim));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(markVisitedTo)

        // M42：TJS 的 bg handler 每画一张背景就报一次。
        TJS_BEGIN_NATIVE_METHOD_DECL(noteBgShown)
        {
            if (numparams >= 1) {
                ttstr v(*param[0]);
                gBgShown = WideToUtf8(v.c_str());
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(noteBgShown)

        // M42：读档前问「这个槽存档那一刻屏幕上是哪张背景」。
        // 空串 = 存档时还没背景（开场/标题），读档就该保持黑的。
        TJS_BEGIN_NATIVE_METHOD_DECL(restoreBgName)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            gRestoreBgName = ScnSlotMetaBg(slot);
            if (result) *result = tTJSVariant(Utf8ToWide(gRestoreBgName.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(restoreBgName)

        // M43：BGM 同样「存档那一刻在放哪首」。
        TJS_BEGIN_NATIVE_METHOD_DECL(noteBgmShown)
        {
            if (numparams >= 1) {
                ttstr v(*param[0]);
                gBgmShown = WideToUtf8(v.c_str());
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(noteBgmShown)

        TJS_BEGIN_NATIVE_METHOD_DECL(restoreBgmName)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            if (result)
                *result = tTJSVariant(Utf8ToWide(ScnSlotMetaBgm(slot).c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(restoreBgmName)

        // M44：立绘同样「存档那一刻是谁站在那」。
        // M47：多人同屏要知道「这张立绘属于谁」。`fgimage/３ムラサメ/ムラサメa`
        // 的角色键是 `fgimage/３ムラサメ` —— 同一角色的换表情必须复用同一层，
        // 否则每句换表情都会开一层，屏幕上最后剩三张脸。
        TJS_BEGIN_NATIVE_METHOD_DECL(fgCharKey)
        {
            std::string out;
            if (numparams >= 1) {
                ttstr v(*param[0]);
                const std::string st = WideToUtf8(v.c_str());
                const size_t p = st.rfind('/');
                out = (p == std::string::npos) ? st : st.substr(0, p);
            }
            if (result) *result = tTJSVariant(Utf8ToWide(out.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(fgCharKey)

        // M49：章节回览。按剧本顺序第 i 个 label 的名字 / 节点下标 / 是否读过。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnLabelCount)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnLabelList.size());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnLabelCount)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnLabelName)
        {
            int i = 0;
            if (numparams >= 1) i = (int)(tjs_int)(*param[0]);
            std::string v;
            if (i >= 0 && i < (int)gScnLabelList.size()) v = gScnLabelList[i].second;
            if (result) *result = tTJSVariant(Utf8ToWide(v.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnLabelName)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnLabelNode)
        {
            int i = 0;
            if (numparams >= 1) i = (int)(tjs_int)(*param[0]);
            long long v = -1;
            if (i >= 0 && i < (int)gScnLabelList.size())
                v = (long long)gScnLabelList[i].first;
            if (result) *result = tTJSVariant((tjs_int64)v);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnLabelNode)

        // 「这一章读过没有」= 该 label 节点之后的第一句对白被读过。
        // 直接用 label 节点本身当判据会太早：label 常出现在换场之后、对白之前。
        // M293：章节回览要能问「这一章读过没有」。已读记录是**按 storage
        // 落盘**的（ScnVisitedFile），读过的章才会有这个文件。
        TJS_BEGIN_NATIVE_METHOD_DECL(markStorageRead)
        {
            std::string st;
            if (numparams >= 1) st = WideToUtf8(ttstr(*param[0]).c_str());
            if (!st.empty()) {
                gScnReadStorages.insert(st);
                std::vector<unsigned char> raw;
                std::string err;
                if (!(ReadStorageBytes(ScnVisitedFile(st), raw, err) && !raw.empty()))
                    galbox::host::WriteTextStorage(ScnVisitedFile(st), "0");
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(markStorageRead)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnStorageRead)
        {
            std::string st;
            if (numparams >= 1) st = WideToUtf8(ttstr(*param[0]).c_str());
            long long v = 0;
            if (!st.empty()) {
                if (gScnReadStorages.count(st)) v = 1;
                else {
                    std::vector<unsigned char> raw;
                    std::string err;
                    if (ReadStorageBytes(ScnVisitedFile(st), raw, err) && !raw.empty()) v = 1;
                }
            }
            if (result) *result = tTJSVariant((tjs_int)v);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnStorageRead)

        // M295：把「哪些章读过」整表清掉（内存表 + 落盘标记）。
        // 背景：M293 给章节回览加了「未读不可跳」，读过的标记是**跨进程持久**的
        // （`__scn_visited_<hash>.txt`）；而原来的 clearVisited 只清当前剧本的
        // 节点级已读（gScnVisited），清不到这张表 —— 于是「全清之后点第一行
        // 应该跳不动」这条判据在同一个 out 目录里跑第二次就不成立了。
        TJS_BEGIN_NATIVE_METHOD_DECL(clearStorageRead)
        {
            for (const auto &st : gScnReadStorages)
                galbox::host::RemoveStorage(ScnVisitedFile(st));
            gScnReadStorages.clear();
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(clearStorageRead)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnLabelSeen)
        {
            int i = 0;
            if (numparams >= 1) i = (int)(tjs_int)(*param[0]);
            long long v = 0;
            if (i >= 0 && i < (int)gScnLabelList.size()) {
                const size_t at = gScnLabelList[i].first;
                for (size_t k = at; k < gScnVisited.size() && k < at + 400; ++k) {
                    if (gScnVisited[k]) { v = 1; break; }
                }
            }
            if (result) *result = tTJSVariant((tjs_int)v);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnLabelSeen)

        // M48：屏幕上第 idx 层现在站着谁（诊断/判据）。
        TJS_BEGIN_NATIVE_METHOD_DECL(slotFgShown)
        {
            int i = 0;
            if (numparams >= 1) i = (int)(tjs_int)(*param[0]);
            // 只回 storage 段：`|` 是诊断串的字段分隔符，把 dress/face
            // 一起塞进去会把后面的字段全截断（诊断串解析踩过）。
            std::string v;
            if (i >= 0 && i < 3) {
                const std::string &all = gFgSlotShown[i];
                const size_t bar = all.find('|');
                v = (bar == std::string::npos) ? all : all.substr(0, bar);
            }
            if (result) *result = tTJSVariant(Utf8ToWide(v.c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(slotFgShown)

        TJS_BEGIN_NATIVE_METHOD_DECL(noteFgShown)
        {
            if (numparams >= 1) {
                ttstr a(*param[0]);
                std::string st = WideToUtf8(a.c_str());
                std::string dr, fa;
                if (numparams >= 2) { ttstr b(*param[1]); dr = WideToUtf8(b.c_str()); }
                if (numparams >= 3) { ttstr c(*param[2]); fa = WideToUtf8(c.c_str()); }
                int sl = -1;
                if (numparams >= 4) sl = (int)(tjs_int)(*param[3]);
                if (st.empty()) gFgShown.clear();
                else gFgShown = st + "|" + dr + "|" + fa;
                if (sl >= 0 && sl < 3) {
                    if (st.empty()) gFgSlotShown[sl].clear();
                    else gFgSlotShown[sl] = st + "|" + dr + "|" + fa;
                }
            }
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(noteFgShown)

        TJS_BEGIN_NATIVE_METHOD_DECL(restoreFgStorage)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            // M48：第二个参数是「第几个立绘」（0..2），默认 0 保持老调用可用。
            int fgIdx = 0;
            if (numparams >= 2) fgIdx = (int)(tjs_int)(*param[1]);
            if (result) *result = tTJSVariant(Utf8ToWide(ScnFgPartAt(slot, fgIdx, 0).c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(restoreFgStorage)

        TJS_BEGIN_NATIVE_METHOD_DECL(restoreFgDress)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            // M48：第二个参数是「第几个立绘」（0..2），默认 0 保持老调用可用。
            int fgIdx = 0;
            if (numparams >= 2) fgIdx = (int)(tjs_int)(*param[1]);
            if (result) *result = tTJSVariant(Utf8ToWide(ScnFgPartAt(slot, fgIdx, 1).c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(restoreFgDress)

        TJS_BEGIN_NATIVE_METHOD_DECL(restoreFgFace)
        {
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            // M48：第二个参数是「第几个立绘」（0..2），默认 0 保持老调用可用。
            int fgIdx = 0;
            if (numparams >= 2) fgIdx = (int)(tjs_int)(*param[1]);
            if (result) *result = tTJSVariant(Utf8ToWide(ScnFgPartAt(slot, fgIdx, 2).c_str()).c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(restoreFgFace)

        TJS_BEGIN_NATIVE_METHOD_DECL(nowMs)
        {
            const long long ms = (long long)std::chrono::duration_cast<
                std::chrono::milliseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
            if (result) *result = tTJSVariant((tjs_int64)ms);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(nowMs)

        // M26：读一本 .ks，解析出其中所有 [select ...] 的参数组。
        TJS_BEGIN_NATIVE_METHOD_DECL(loadSelectArgs)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr st(*param[0]);
            const std::string storage = WideToUtf8(st.c_str());
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            const std::wstring w = galbox::host::DecodeText(bytes);
            std::vector<std::vector<std::string>> groups;
            CollectSelectGroups(w, groups);
            gKselGroups[storage] = groups;
            if (result) *result = tTJSVariant((tjs_int)(long long)groups.size());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadSelectArgs)

        // M26：选项命中后把游标拨到目标标签，下一段从那里继续。
        TJS_BEGIN_NATIVE_METHOD_DECL(scnChoose)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            ttstr tg(*param[0]);
            std::string label = WideToUtf8(tg.c_str());
            if (!label.empty() && label[0] == '*') label.erase(0, 1);
            auto it = gScnLabels.find(label);
            if (it == gScnLabels.end()) {
                // 兜底：标签表可能来自「宿主切节点」以外的路径（剧本由 TJS 自己
                // loadScenario 打开时就没有表）。直接扫缓存节点里的 Label。
                for (size_t k = 0; k < gScnNodes.size(); ++k) {
                    if (gScnNodes[k].type == galbox::KagType::Label &&
                        gScnNodes[k].text == label) {
                        gScnLabels[label] = k;
                        it = gScnLabels.find(label);
                        break;
                    }
                }
            }
            if (it == gScnLabels.end()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            gScnCursor = it->second;
            ++gScnChooses;
            if (result) *result = tTJSVariant((tjs_int)(long long)gScnCursor);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnChoose)

        TJS_BEGIN_NATIVE_METHOD_DECL(selectArgCount)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            ttstr st(*param[0]);
            const std::string storage = WideToUtf8(st.c_str());
            const int g = (int)(tjs_int)(*param[1]);
            auto it = gKselGroups.find(storage);
            tjs_int n = 0;
            if (it != gKselGroups.end() && g >= 0 && (size_t)g < it->second.size())
                n = (tjs_int)it->second[(size_t)g].size();
            if (result) *result = tTJSVariant(n);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(selectArgCount)

        TJS_BEGIN_NATIVE_METHOD_DECL(selectArg)
        {
            if (numparams < 3) return TJS_E_BADPARAMCOUNT;
            ttstr st(*param[0]);
            const std::string storage = WideToUtf8(st.c_str());
            const int g = (int)(tjs_int)(*param[1]);
            const int idx = (int)(tjs_int)(*param[2]);
            std::string v;
            auto it = gKselGroups.find(storage);
            if (it != gKselGroups.end() && g >= 0 && (size_t)g < it->second.size()) {
                const auto &grp = it->second[(size_t)g];
                if (idx >= 0 && (size_t)idx < grp.size()) v = grp[(size_t)idx];
            }
            const std::wstring wv = Utf8ToWide(v.c_str());
            if (result) *result = ttstr(wv.c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(selectArg)

        // M23：把光标拨到第 n 个节点（存档槽/进度条/快进都要它）。
        TJS_BEGIN_NATIVE_METHOD_DECL(seekScnCursor)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            const long long n = (long long)(tjs_int)(*param[0]);
            if (gScnNodes.empty()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            if (n < 0) gScnCursor = 0;
            else if (n > (long long)gScnNodes.size()) gScnCursor = (long long)gScnNodes.size();
            else gScnCursor = n;
            if (result) *result = tTJSVariant((tjs_int)gScnCursor);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(seekScnCursor)

        // 读档：重新解析剧本（节点缓存要重建），然后把光标拨回存档点 ——
        // 下一次 loadScnScriptSeg 就从那一句继续。
        TJS_BEGIN_NATIVE_METHOD_DECL(loadScnProgress)
        {
            std::vector<unsigned char> raw;
            std::string err;
            int slot = 0;
            if (numparams >= 1) slot = (int)(tjs_int)(*param[0]);
            if (!ReadStorageBytes(ScnSlotFile(slot), raw, err)) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            std::string body((const char *)raw.data(), raw.size());
            size_t nl = body.find('\n');
            if (nl == std::string::npos) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            const std::string storage = body.substr(0, nl);
            std::string num = body.substr(nl + 1);
            while (!num.empty() && (num.back() == '\n' || num.back() == '\r'))
                num.pop_back();
            const long long want = std::atoll(num.c_str());
            // 直接复用解析路径（和 native loadScnScript 同一条）。
            const bool ok = LoadScnIntoCache(storage);
            const std::string perr = gScnPlayError;
            if (!ok) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            if (!perr.empty()) {
                if (result) *result = tTJSVariant((tjs_int)-1);
                return TJS_S_OK;
            }
            gScnLoadedStorage = storage;   // M281：读档要换播哪一本，TJS 侧需要知道
            // 第三、四行是 M293 加的「标签锚 + 相对偏移」；老存档没有这两行。
            std::string anchorLbl;
            long long anchorOff = -1;
            {
                std::size_t p2 = body.find('\n', nl + 1);
                if (p2 != std::string::npos) {
                    anchorLbl = body.substr(nl + 1, p2 - nl - 1);
                    std::string offs = body.substr(p2 + 1);
                    while (!offs.empty() && (offs.back() == '\n' || offs.back() == '\r'))
                        offs.pop_back();
                    anchorOff = std::atoll(offs.c_str());
                }
            }
            gScnCursor = (want < 0) ? 0 : (size_t)want;
            if (!anchorLbl.empty() && anchorOff >= 0) {
                auto ita = gScnLabels.find(anchorLbl);
                if (ita != gScnLabels.end())
                    gScnCursor = ita->second + 1 + (size_t)anchorOff;
                gScnAnchorLabel = anchorLbl;
                gScnAnchorBase = ita == gScnLabels.end()
                    ? 0 : ita->second + 1;
            } else {
                gScnAnchorLabel.clear();
                gScnAnchorBase = 0;
            }
            if (gScnCursor > gScnNodes.size()) gScnCursor = gScnNodes.size();
            ++gScnLoads;
            gScnSaveCursor = (long long)gScnCursor;
            if (result) *result = tTJSVariant((tjs_int)(long long)gScnCursor);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadScnProgress)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnLoadedStorage)
        {
            if (result) *result = tTJSVariant(ttstr(Utf8ToWide(gScnLoadedStorage.c_str()).c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnLoadedStorage)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSegCount)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnSegCount);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSegCount)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSegCursor)
        {
            if (result) *result = tTJSVariant((tjs_int)(long long)gScnCursor);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSegCursor)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnSegTotal)
        {
            if (result) *result = tTJSVariant((tjs_int)(long long)gScnNodes.size());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnSegTotal)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnPlayCount)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnPlayCount);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnPlayCount)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnPlayTexts)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnPlayTexts);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnPlayTexts)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnPlayScenes)
        {
            if (result) *result = tTJSVariant((tjs_int)gScnPlayScenes);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnPlayScenes)

        TJS_BEGIN_NATIVE_METHOD_DECL(scnPlayError)
        {
            if (result) *result = tTJSVariant(ttstr(Utf8ToWide(gScnPlayError.c_str()).c_str()));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(scnPlayError)

TJS_BEGIN_NATIVE_METHOD_DECL(loadWebp)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            int gid = (int)(*param[0]);
            std::string storage = WideToUtf8(ttstr(*param[1]).c_str());
            auto it = gVisual.layers.find(gid);
            if (it == gVisual.layers.end()) {
                gLastImageError = "no-layer:" + std::to_string(gid);
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            VisualLayer &L = it->second;
            // M11：同一层反复要同一张图时别重解码。剧情每句都把立绘重挂一遍，
            // 层已复用（M10），图却没变 —— 以前每句都读一遍 700 KB 的 TLG、
            // 重编 base64、++imageRev，平台跟着重建纹理。图没变就什么都不做。
            if (L.imagePath == storage && L.hasImage()) {
                gLastImageError.clear();
                if (result) *result = tTJSVariant((tjs_int)1);
                return TJS_S_OK;
            }
            std::vector<unsigned char> bytes;
            std::string err;
            if (!ReadStorageBytes(storage, bytes, err)) {
                ++gImageFailures;
                L.imagePath = "readfail:" + storage;
                gLastImageError = "read:" + err + ":" + storage;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            int w = 0, h = 0;
            if (!WebpCanvasSize(bytes, &w, &h)) {
                ++gImageFailures;
                L.imagePath = "notwebp:" + storage;
                gLastImageError = "webp:not-a-webp:" + storage;
                if (result) *result = tTJSVariant((tjs_int)0);
                return TJS_S_OK;
            }
            L.image.clear();
            L.webpB64 = Base64Encode(bytes.data(), bytes.size());
            L.imgW = w;
            L.imgH = h;
            L.imagePath = storage;
            L.pimgBlock = -1;
            ++L.imageRev;
            ++gImagesDecoded;
            gLastImageError.clear();
            if (result) *result = tTJSVariant((tjs_int)1);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(loadWebp)

        // 这张图**真的能解**吗？坑：ReadStorageBytes 对不存在的路径也「成功」
        // 返回 0 字节，于是 loadWebp 只报 not-a-webp，脚本分不清「缺图」和
        // 「坏图」。M6 的服装兜底需要一个可信的存在性探针，就是它。
        TJS_BEGIN_NATIVE_METHOD_DECL(webpExists)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            std::string storage = WideToUtf8(ttstr(*param[0]).c_str());
            std::vector<unsigned char> bytes;
            std::string err;
            int w = 0, h = 0;
            bool ok = ReadStorageBytes(storage, bytes, err) && bytes.size() > 16 &&
                      WebpCanvasSize(bytes, &w, &h);
            if (result) *result = tTJSVariant((tjs_int)(ok ? 1 : 0));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(webpExists)

        // 骨架里没有 printf；排查「选层怎么选的」只能靠这个出口。
        TJS_BEGIN_NATIVE_METHOD_DECL(note)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            const std::string msg = WideToUtf8(ttstr(*param[0]).c_str());
            // M271：TJS 侧的 UI 状态走这条已有的 note 通道上报（不打印，免得
            // 每开一次菜单多一行日志）：`@@ui:menuopen=1` / `=0`。
            if (msg.size() >= 10 && msg.compare(0, 10, "@@ui:panel") == 0) {
                if (std::getenv("GALBOX_UI_DEBUG"))
                    std::fprintf(stderr, "[uip] %s\n", msg.c_str());
                GbUiPanelParse(msg.size() > 11 ? msg.substr(11) : std::string());
                GbUiPanelSync();
                return TJS_S_OK;
            }
            std::fprintf(stderr, "[tjs] %s\n", msg.c_str());
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(note)

        TJS_BEGIN_NATIVE_METHOD_DECL(imageWidth)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            int gid = (int)(*param[0]);
            auto it = gVisual.layers.find(gid);
            if (result) *result = tTJSVariant((tjs_int)(it == gVisual.layers.end() ? 0 : it->second.imgW));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(imageWidth)

        // M277：把某个角色的「旧立绘层」收干净。
        //
        // 真包里换装/换表情时，`[fg]` 会从主/副两个 Conductor 发起，各自的
        // 槽池互不可见 —— 结果上一套衣服（寝間着）那几张还会留在屏幕上，
        // 叠在当前的私服上：自验 f299 实拍就是「黄色和服右边多出一块白、
        // 边界一条硬切线」。槽池没法跨 Conductor 共享（`window` 对象上写
        // 成员会抛），所以改成「按角色前缀 + 本轮保留清单」在宿主侧收层：
        // 凡是 imagePath 以 `fgimage/<stem>_0_` 开头、又不在本轮清单里的层，
        // 一律置为不可见。别的角色前缀不受影响，同屏双人不会互相吃掉。
        TJS_BEGIN_NATIVE_METHOD_DECL(hideFgExcept)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            const std::string prefix = WideToUtf8(ttstr(*param[0]).c_str());
            const std::string keep = WideToUtf8(ttstr(*param[1]).c_str());
            std::set<int> keepIds;
            {
                long v = 0;
                bool has = false;
                for (std::size_t i = 0; i <= keep.size(); ++i) {
                    const char ch = (i < keep.size()) ? keep[i] : ',';
                    if (ch >= '0' && ch <= '9') { v = v * 10 + (ch - '0'); has = true; }
                    else { if (has) keepIds.insert((int)v); v = 0; has = false; }
                }
            }
            int hidden = 0;
            for (auto &kv : gVisual.layers) {
                VisualLayer &L = kv.second;
                if (L.imagePath.size() < prefix.size()) continue;
                if (L.imagePath.compare(0, prefix.size(), prefix) != 0) continue;
                if (keepIds.count(L.id)) continue;
                if (!L.visible) continue;
                L.visible = false;
                ++hidden;
            }
            if (result) *result = tTJSVariant((tjs_int)hidden);
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(hideFgExcept)

        TJS_BEGIN_NATIVE_METHOD_DECL(imageHeight)
        {
            if (numparams < 1) return TJS_E_BADPARAMCOUNT;
            int gid = (int)(*param[0]);
            auto it = gVisual.layers.find(gid);
            if (result) *result = tTJSVariant((tjs_int)(it == gVisual.layers.end() ? 0 : it->second.imgH));
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(imageHeight)

        TJS_BEGIN_NATIVE_METHOD_DECL(setWindow)
        {
            if (numparams < 2) return TJS_E_BADPARAMCOUNT;
            // 传 0 表示「用宿主当前屏幕尺寸」：骨架里的 width/height 会被
            // KAGWindow.tjs 覆盖成 scWidth/scHeight，构造那一刻还没有值。
            const double w = (double)param[0]->AsReal();
            const double h = (double)param[1]->AsReal();
            gVisual.width = w > 0 ? w : (double)gScreenWidth;
            gVisual.height = h > 0 ? h : (double)gScreenHeight;
            if (numparams >= 3) gVisual.visible = param[2]->AsInteger() != 0;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(setWindow)

        TJS_BEGIN_NATIVE_METHOD_DECL(clear)
        {
            // M4l 修正：**不能**把 layers 整表删掉。脚本侧的 Layer 对象还
            // 攥着自己的 _gid，表一清这些 id 就全悬空 —— 之后 setLayer 返回
            // TJS_E_INVALIDPARAM、decodeImage 报 no-layer，清屏后的每一次
            // 铺图都会静默失败（M4i 的标题背景正是踩在这个时序里）。
            // 清屏的正确语义是「所有层清像素 + 不可见」，不是「把场景图拆了」。
            for (auto &kv : gVisual.layers) {
                VisualLayer &L = kv.second;
                L.image.clear();
                L.webpB64.clear();
                L.imageB64.clear();
                L.imgW = 0;
                L.imgH = 0;
                L.pimgBlock = -1;
                L.imagePath.clear();
                // M129：清屏也要把**绘制指令**丢掉。只清像素不清 ops，屏幕上
                // 会留着上一帧的字/色块（平台按 ops 合成），层虽然不可见但
                // 下一帧铺图时旧字会跟着一起回来。
                if (L.id == gLastTextGid) {
                    const std::string t = GbRebuildLayerText(L.id);
                    if (!t.empty()) gLastTextCache = t;
                }
                for (auto &o : L.ops) if (o.kind == 1 && gTextVisibleNow > 0) --gTextVisibleNow;
                L.ops.clear();
                L.visible = false;
                L.opacity = 0;
                ++L.imageRev;
            }
            gVisual.droppedOps = 0;
            return TJS_S_OK;
        }
        TJS_END_NATIVE_METHOD_DECL(clear)

        TJS_END_NATIVE_MEMBERS
    }
    static tjs_uint32 ClassID;
};

tjs_uint32 tTJSNC_GalBoxVisual::ClassID = (tjs_uint32)-1;

void RegisterGalBoxVisualClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_GalBoxVisual();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("GalBoxVisual"), NULL, &val, global);
}

void RegisterScriptsClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_Scripts();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("Scripts"), NULL, &val, global);
}

void RegisterStoragesClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_Storages();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("Storages"), NULL, &val, global);
}

void RegisterSystemClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_System();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("System"), NULL, &val, global);
}

void RegisterDebugClass(tTJS *engine) {
    iTJSDispatch2 *global = engine->GetGlobalNoAddRef();
    if (!global) return;
    iTJSDispatch2 *dsp = new tTJSNC_Debug();
    tTJSVariant val;
    val = tTJSVariant(dsp, NULL);
    dsp->Release();
    global->PropSet(TJS_MEMBERENSURE, TJS_W("Debug"), NULL, &val, global);
}

// ---- M2e-2：加载 GalBox 自写的 Layer 骨架 --------------------------------
// 官方 `Layer` 是 kirikiri2/src/core/visual/LayerIntf.cpp 里的原生类（293 KB，
// 绑死 Windows tp_stub）。KAG 的 20 个系统脚本里有 18 个 `extends Layer`，
// 没有它一个都跑不起来。M2e-2 先用一份**纯 TJS2 的骨架**顶上，让这些脚本
// 能真正被实例化，从而把「下一批缺哪个成员」逼出来。
//
// 刻意**不**经过 Scripts.execStorage：那会把 execStorageAttempts /
// scriptTrace / lastScriptError 三条判据一起污染，「官方脚本加载序列」
// 就失真了（M2e-1 刚在 lastResolvedPath 上踩过坑）。
// 同样**不**调用 CaptureCurrentException()：骨架的失败不是入口脚本的错，
// 不该占用 fatalBlock/fatalLine；它的信息单独走 JSON 的 shim 字段。
// M99：给 TJS2 注入「按类名查全局」的钩子（instance.类名 取类对象）。
static tTJS *gCompatEngine = NULL;
static bool GalBoxResolveClassByName(const tjs_char *name, tTJSVariant *out) {
    if (!gCompatEngine || !name || !out) return false;
    iTJSDispatch2 *g = gCompatEngine->GetGlobalNoAddRef();
    if (!g) return false;
    return TJS_SUCCEEDED(g->PropGet(0, name, NULL, out, g)) ? true : false;
}

static bool LoadEngineShim(tTJS *engine) {
    // 骨架是**系统层**，不是游戏资源，所以从 M127 起**内嵌进二进制**
    // （ShimSources.cpp，由 tools/gen_shim_sources.py 从
    // native/KAG/src/system/GalBox*.tjs 生成）。
    //
    // 为什么要内嵌：以前逐条 `IsExistentStorage("system/GalBoxWindow.tjs")`
    // 才装，于是**裸目录包一个 shim 都不装** —— 从 data.xp3 切出来的真包、
    // 用户拖进来的游戏目录、iOS 上导入的文件夹，第一条
    // `Window.movieQualitySelectMenuItem = ...` 就死在
    // `Member "Window" does not exist`。不能让用户往游戏目录里塞文件。
    //
    // 为什么还保留「存储优先」这一支：M2e/M2f/M2g/M2h 的负向对照夹具是
    // **删掉某一个 GalBox*.tjs** 来证明「没有它就退化成旧行为」。包里的
    // system/ 只要出现任意一个 GalBox*.tjs，就说明这是夹具（真游戏不会带
    // 这些文件），此时按老规矩逐文件从存储读，删掉哪个就少装哪个；
    // 一个都没有时才是真实用户包，全部用内嵌。
    if (!engine) { gShimStatus = "error: no engine"; return false; }
    const char *noShim = std::getenv("GALBOX_NO_SHIM");
    if (noShim && *noShim && std::strcmp(noShim, "0") != 0) {
        gShimStatus = "disabled";
        return false;
    }
    const galbox::host::GalBoxShimSource *shims = galbox::host::GalBoxShims();
    const int shimCount = galbox::host::GalBoxShimCount();
    bool packHasShim = false;
    for (int i = 0; i < shimCount; ++i) {
        if (galbox::host::IsExistentStorage(shims[i].path)) { packHasShim = true; break; }
    }
    // tag 只在**真正装载成功**时进 status —— run #38 里 Window 骨架是语法
    // 错误，可状态串里照样出现了 "M2E3_WINDOW_SKELETON"，判据差点被骗过去。
    // 失败另进 failed，串在状态末尾的 "!failed:" 之后。
    std::string status;
    std::string failed;
    bool any = false;
    for (int i = 0; i < shimCount; ++i) {
        const char *path = shims[i].path;
        const char *tag = shims[i].tag;
        std::wstring pathW = Utf8ToWide(path);
        ttstr pathT(pathW.c_str());
        std::wstring srcW;
        if (packHasShim) {
            // 夹具模式：老行为，文件在才装。
            if (!galbox::host::IsExistentStorage(path)) continue;
            iTJSTextReadStream *st = TJSCreateTextStreamForRead(pathT, ttstr());
            if (!st) { failed += failed.empty() ? "" : ";"; failed += tag; failed += ":open"; continue; }
            tTJSString body;
            try {
                st->Read(body, 0);
                st->Destruct();
            } catch (...) {
                try { st->Destruct(); } catch (...) {}
                failed += failed.empty() ? "" : ";";
                failed += tag;
                failed += ":read";
                continue;
            }
            any = true;
            try {
                engine->ExecScript(body.c_str(), NULL, NULL, pathT.c_str(), 0);
                if (!status.empty()) status += "+";
                status += tag;
            } catch (const TJS::eTJSScriptError &e) {
                std::string blk = e.GetBlockName() ? WideToUtf8(e.GetBlockName()) : "?";
                std::ostringstream line;
                line << e.GetSourceLine();
                failed += failed.empty() ? "" : ";";
                failed += tag; failed += ":"; failed += blk; failed += ":";
                failed += line.str(); failed += ": ";
                failed += WideToUtf8(e.GetMessage().c_str());
            } catch (const TJS::eTJS &e) {
                failed += failed.empty() ? "" : ";";
                failed += tag; failed += ":";
                failed += WideToUtf8(e.GetMessage().c_str());
            } catch (...) {
                failed += failed.empty() ? "" : ";";
                failed += tag; failed += ":unknown";
            }
            continue;
        }
        // 真实包：用内嵌源码。内嵌串是 UTF-8 字节串而 tjs_char 是宽字符，
        // 必须先转宽再构造 —— 直接把 const char* 塞给 tTJSString 会按
        // 「每字节一个宽字符」解释，编出来的脚本必然语法错，整条启动链静默
        // 死在 `tTJS construction threw @register`（stage 还没走到 shim）。
        srcW = Utf8ToWide(shims[i].src);
        tTJSString body(srcW.c_str());
        any = true;
        try {
            engine->ExecScript(body.c_str(), NULL, NULL, pathT.c_str(), 0);
            if (!status.empty()) status += "+";
            status += tag;
        } catch (const TJS::eTJSScriptError &e) {
            std::string blk = e.GetBlockName() ? WideToUtf8(e.GetBlockName()) : "?";
            std::ostringstream line;
            line << e.GetSourceLine();
            failed += failed.empty() ? "" : ";";
            failed += tag; failed += ":"; failed += blk; failed += ":";
            failed += line.str(); failed += ": ";
            failed += WideToUtf8(e.GetMessage().c_str());
        } catch (const TJS::eTJS &e) {
            failed += failed.empty() ? "" : ";";
            failed += tag; failed += ":";
            failed += WideToUtf8(e.GetMessage().c_str());
        } catch (...) {
            failed += failed.empty() ? "" : ";";
            failed += tag; failed += ":unknown";
        }
    }
    if (!any) { gShimStatus = "absent"; return false; }
    gShimStatus = status;
    if (!failed.empty()) {
        // 注意：`(cond ? "" : "!") + "failed:"` 是 `const char* + const char[8]`，
        // 编译器直接报 invalid operands（run #39 红的原因）。逐段拼，别混着加。
        if (!gShimStatus.empty()) gShimStatus += "!";
        gShimStatus += "failed:";
        gShimStatus += failed;
    }
    return failed.empty();
}

}  // namespace

extern "C" int GalBoxTJS2Available(void) { return 1; }

extern "C" void GalBoxTJS2Free(char *p) { std::free(p); }

extern "C" int GalBoxTJS2Install(void *archive, const char *storageRoot,
                                 const char *bundleRoot) {
    if (!archive) return 0;
    galbox::host::Install(static_cast<galbox::XP3Archive *>(archive),
                          storageRoot ? storageRoot : "",
                          bundleRoot ? bundleRoot : "");
    return galbox::host::IsInstalled() ? 1 : 0;
}

// M50：兼容模式（见 HostStreams.cpp 的 gIgnoreGameSystem）。
// M53：per-game 隔离。key 用包名/目录名，清洗在 host 层做。
extern "C" void GalBoxTJS2SetGameKey(const char *key) {
    galbox::host::SetGameKey(key ? key : "");
}

extern "C" const char *GalBoxTJS2GameKey(void) {
    static std::string s;
    s = galbox::host::GameKey();
    return s.c_str();
}

extern "C" void GalBoxTJS2SetIgnoreGameSystem(int v) {
    galbox::host::SetIgnoreGameSystem(v != 0);
}

extern "C" void GalBoxTJS2SetGameSystemFirst(int v) {
    galbox::host::SetGameSystemFirst(v != 0);
}

// M50：读回开关。TJS 侧的 loadScenario 用它判断「要不要真解析剧本」，
// ObjC++ 侧用它做诊断 —— 一直没有定义，第一次真编 iOS 时是九个
// undeclared identifier 之一。
extern "C" int GalBoxTJS2IgnoreGameSystem(void) {
    return galbox::host::IgnoreGameSystem() ? 1 : 0;
}

extern "C" void GalBoxTJS2Uninstall(void) {
    ReleaseRetainedEngine();
    galbox::host::Uninstall();
    // M14：换场景时把剧情进度一起清掉，否则下一个场景的 textFrames 会
    // 接着上一个场景的计数往下数（REALSCN 112 → REALSCNTAP 113）。
    gTextFrames = 0;
    gTextOps = 0;
    gTextVisiblePeak = 0;
    gTextVisibleNow = 0;
    gScnNodes.clear();
    gScnCursor = 0;
    gScnSegCount = 0;
    gScnSegEnds = 0;
}

// M250：快照里的数值必须是 JSON 合法数字。真包的图层布局表达式会产生
// NaN（面板层 left 算出 -nan），iostream 原样打印成 `-nan`，平台侧
// JSONDecoder 直接整份失败 —— 自验渲染也就拿不到任何一帧。这里统一兜底。
static inline double GbJsonNum(double v) {
    if (v != v) return 0.0;                       // NaN
    if (v > 1.0e12 || v < -1.0e12) return 0.0;    // inf / 溢出
    return v;
}

extern "C" char *GalBoxTJS2VisualSnapshot(void) {
    if (gMenuPanelGid >= 0) GbUiPanelSync();
    std::vector<const VisualLayer *> list;
    list.reserve(gVisual.layers.size());
    for (const auto &kv : gVisual.layers) list.push_back(&kv.second);
    std::sort(list.begin(), list.end(),
              [](const VisualLayer *a, const VisualLayer *b) { return a->seq < b->seq; });

    std::ostringstream js;
    js.setf(std::ios::fixed);
    js.precision(2);
    // M4o：**可见**层里的文字 op 数。只进快照不算上屏 —— 层不可见时平台照样
    // 什么都不画，所以这一项才是「玩家真能看到字」的判据。
    unsigned vtext = 0;
    for (const VisualLayer *L : list) {
        if (!L->visible) continue;
        for (const auto &op : L->ops)
            if (op.kind == 1) ++vtext;
    }
    // M10：真正会画出像素、并且落在窗口里的图层数。有图不等于看得见 ——
    // 层可能 visible=false、w/h 是 0、或者被挪到屏幕外。这一项是「画面里
    // 真的有东西」的度量。
    unsigned pictured = 0, inWin = 0;
    const double winW = (double)gVisual.width, winH = (double)gVisual.height;
    for (const VisualLayer *L : list) {
        if (!L->hasImage()) continue;
        ++pictured;
        if (!L->visible) continue;
        if (L->width <= 0 || L->height <= 0) continue;
        const double x1 = L->left + L->width, y1 = L->top + L->height;
        if (x1 <= 0 || y1 <= 0 || L->left >= winW || L->top >= winH) continue;
        ++inWin;
    }
    js << "{\"textVisibleOps\":" << vtext
       << ",\"textVisiblePeak\":" << gTextVisiblePeak
       << ",\"window\":{\"width\":" << gVisual.width
       << ",\"height\":" << gVisual.height
       << ",\"visible\":" << (gVisual.visible ? "true" : "false") << "}"
       << ",\"droppedOps\":" << gVisual.droppedOps
       // M4y：本帧峰值文字 op —— 剧情一次跑上百句，跑完时消息层可能已被
       // 清屏（末尾 textVisibleOps=0 是正常的），所以「真写过字」要看峰值。
       << ",\"maxFrameTextOps\":" << gMaxFrameTextOps
       << ",\"textFrames\":" << gTextFrames
       // M16：剧情分段观测面 —— 段数就是「已经喂给 KAG 的句子数」。
       << ",\"scnSegs\":" << gScnSegCount
       << ",\"transReports\":" << gTransReports
       // M71：字节码加载次数随快照一起报出来，判据才能区分
       // 「真走了 LoadByteCode」和「刚好没抛」。
       << ",\"byteCodeLoads\":" << gByteCodeLoads
       << ",\"windowFills\":" << gWindowFills
       << ",\"lastTextLayer\":\"" << JsonEscape(gLastTextLayerSize) << "\""
       // M129f：剧情对白到底出了多少句、最后一句是什么 —— 这是「看得见正文」
       // 的判据本体（textOps/textFrames 只能证明画过东西）。
       << ",\"dialogLines\":" << gDialogLines
       << ",\"lastDialog\":\"" << JsonEscape(gLastDialogLine) << "\""
       << ",\"picturedLayers\":" << pictured
       << ",\"picturedInWindow\":" << inWin
       // M12：真游戏的声音从 SE.tjs / BGM.tjs 走 open+play 下来，这里记的是
       // 「TJS 到底要求宿主播了多少次」—— 0 就等于整部游戏一声不响。
       << ",\"soundPlays\":" << gSoundPlays
       << ",\"soundStops\":" << gSoundStops
       << ",\"lastSound\":\"" << JsonEscape(gLastSound) << "\""
       << ",\"layers\":[";
    for (size_t i = 0; i < list.size(); ++i) {
        const VisualLayer &L = *list[i];
        if (i) js << ",";
        js << "{\"id\":" << L.id << ",\"parent\":" << L.parent
           << ",\"left\":" << GbJsonNum(L.left) << ",\"top\":" << GbJsonNum(L.top)
           << ",\"width\":" << GbJsonNum(L.width) << ",\"height\":" << GbJsonNum(L.height)
           << ",\"opacity\":" << L.opacity
           << ",\"visible\":" << (L.visible ? "true" : "false")
           << ",\"seq\":" << L.seq;
        // M22：转场元数据。只在有过渡时下发（每帧重建整段 JSON，别给所有层都加）。
        if (L.transMs > 0) {
            js << ",\"transMs\":" << L.transMs
               << ",\"transMethod\":\"" << JsonEscape(L.transMethod) << "\"";
        }
        // M3f：把图层的 RGBA 交给平台。UI 侧拿到就能直接建纹理。
        if (L.hasImage()) {
            long long pixels = (long long)L.imgW * (long long)L.imgH;
            if (pixels <= 4096LL * 4096LL) {
                js << ",\"image\":{\"w\":" << L.imgW
                   << ",\"h\":" << L.imgH
                   << ",\"rev\":" << L.imageRev
                   << ",\"storage\":\"" << JsonEscape(L.imagePath) << "\"";
                if (L.imageRev == L.lastSentRev) {
                    // M3k：同一张图不再重发 base64；平台按 rev 复用纹理。
                    js << ",\"rgba\":\"\",\"rgbaOmitted\":true}";
                } else if (!L.webpB64.empty()) {
                    // M4k：pimg 图层 —— 平台侧用 UIImage(data:) 直接解 WebP。
                    // 仍然发 "rgba":""，否则 Decodable 会因为缺字段整份失败（M3k 的坑）。
                    js << ",\"rgba\":\"\",\"webp\":\"" << L.webpB64
                       << "\",\"block\":" << L.pimgBlock << "}";
                    L.lastSentRev = L.imageRev;
                } else {
                    js << ",\"rgba\":\"" << L.imageB64 << "\"}";
                    L.lastSentRev = L.imageRev;
                }
            } else {
                js << ",\"imageTooLarge\":true";
            }
        } else if (!L.imagePath.empty()) {
            js << ",\"imageFailed\":\"" << JsonEscape(L.imagePath) << "\"";
        }
        js << ",\"ops\":[";
        for (size_t k = 0; k < L.ops.size(); ++k) {
            const VisualOp &op = L.ops[k];
            if (k) js << ",";
            if (op.kind == 1) {
                js << "{\"kind\":\"drawText\",\"x\":" << GbJsonNum(op.x) << ",\"y\":" << GbJsonNum(op.y);
                // 只在真给了字号时才发 —— m1v 的 5 参直调保持原来的字段顺序。
                if (op.size > 0) js << ",\"size\":" << op.size;
                js << ",\"color\":" << op.color
                   << ",\"text\":\"" << JsonEscape(op.text) << "\"}";
            } else {
                js << "{\"kind\":\"fillRect\",\"x\":" << GbJsonNum(op.x) << ",\"y\":" << GbJsonNum(op.y)
                   << ",\"w\":" << GbJsonNum(op.w) << ",\"h\":" << GbJsonNum(op.h)
                   << ",\"color\":" << op.color << ",\"opacity\":" << op.opacity << "}";
            }
        }
        js << "]}";
    }
    js << "]}";
    return DupString(js.str());
}

extern "C" void GalBoxTJS2VisualClear(void) {
    gVisual.layers.clear();
    gVisual.droppedOps = 0;
    gVisual.visible = true;
}

// M1b：内置演示脚本。**刻意不走 KAG 骨架**：M1b 要证明的是「场景图 → 屏幕」
// 这条渲染链，不能因为 M2 的 kag.tjs 还没挂上就没数据可画。脚本只调
// GalBoxVisual，任何已安装的宿主都能跑。
static const char *kVisualDemoUTF8 =
    "GalBoxVisual.clear();\n"
    "GalBoxVisual.setWindow(1280, 720, 1);\n"
    "var bg = GalBoxVisual.allocLayer();\n"
    "GalBoxVisual.setLayer(bg, -1, 0, 0, 1280, 720, 255, 1);\n"
    "GalBoxVisual.fillRect(bg, 0, 0, 1280, 720, 0x101820, 255);\n"
    "var box = GalBoxVisual.allocLayer();\n"
    "GalBoxVisual.setLayer(box, bg, 160, 120, 960, 480, 255, 1);\n"
    "GalBoxVisual.fillRect(box, 0, 0, 960, 480, 0x2A4A6A, 255);\n"
    "GalBoxVisual.drawText(box, 40, 40, \"GalBox M1b 场景图\", 0xFFFFFF);\n"
    "var foot = GalBoxVisual.allocLayer();\n"
    "GalBoxVisual.setLayer(foot, -1, 0, 620, 1280, 100, 200, 1);\n"
    "GalBoxVisual.fillRect(foot, 0, 0, 1280, 100, 0x000000, 255);\n";

extern "C" char *GalBoxTJS2RunVisualDemo(void) {
    // 演示接口要能**脱离游戏包**工作：预览页可能在用户还没跑过 startup 时打开。
    // 没有活动引擎就临时起一个「只有宿主类、没有 KAG 骨架」的引擎跑完即释放
    // —— 场景图是纯 C++ 全局数据，引擎析构后依然可读，下一次 ExecScript 也不会
    // 撞上残留引擎。
    tTJS *tempEngine = nullptr;
    tTJS *engine = gActiveEngine;
    if (!engine) {
        try {
            tempEngine = new tTJS();
            RegisterScriptsClass(tempEngine);
            RegisterStoragesClass(tempEngine);
            RegisterSystemClass(tempEngine);
            RegisterDebugClass(tempEngine);
            RegisterPluginsClass(tempEngine);
            RegisterGalBoxVisualClass(tempEngine);
            RegisterGalBoxSoundClass(tempEngine);
            engine = tempEngine;
        } catch (...) {
            if (tempEngine) { try { tempEngine->Release(); } catch (...) {} }
            return nullptr;
        }
    }
    try {
        std::wstring wide = Utf8ToWide(kVisualDemoUTF8);
        ttstr body(wide.c_str());
        tTJSString src(body);
        ttstr name(TJS_W("m1b_visual_demo"));
        engine->ExecScript(src.c_str(), nullptr, nullptr, name.c_str(), 0);
    } catch (...) {
        CaptureCurrentException();
        if (tempEngine) { try { tempEngine->Release(); } catch (...) {} }
        return nullptr;
    }
    if (tempEngine) { try { tempEngine->Release(); } catch (...) {} }
    return GalBoxTJS2VisualSnapshot();
}

// M2c：让上层把真实屏幕尺寸告诉 TJS2（System.screenWidth / desktopWidth）。
// 未调用时用 1280x720，UI 侧接上 UIScreen 后以实际值覆盖。
extern "C" void GalBoxTJS2SetScreenSize(int width, int height) {
    if (width > 0) gScreenWidth = static_cast<unsigned>(width);
    if (height > 0) gScreenHeight = static_cast<unsigned>(height);
}

extern "C" char *GalBoxTJS2SmokeTest(const char *probeFile) {
    if (!galbox::host::IsInstalled())
        return DupString(MakeResult(false, "host not installed", -1, "", 0, 0));

    const unsigned readsBefore = galbox::host::ReadCallCount();
    const unsigned writesBefore = galbox::host::WriteCallCount();
    long long evalValue = -1;
    std::string reason;
    bool engineOk = false;

    tTJS *engine = NULL;
    try {
        engine = new tTJS();
        tTJSVariant result;

        // 每段单独包 try：失败时精确报出是 eval / load / save 哪一步，
        // 而不是笼统一句 "TJS2 exception"（run #17 就是被这句藏住了根因）。
        try {
            engine->EvalExpression(TJS_W("1+2*3"), &result, NULL,
                                   TJS_W("m1c-eval"), 0);
            evalValue = static_cast<long long>(result.AsInteger());
            engineOk = (evalValue == 7);
            if (!engineOk) reason = "eval(1+2*3) != 7";
        } catch (...) {
            reason = "eval threw";
        }

        // 经 TJS2 脚本触发宿主「读」：Array.load 会调 TJSCreateTextStreamForRead。
        if (reason.empty() && probeFile && *probeFile) {
            try {
                std::wstring script = L"var a = new Array(); a.load(\"";
                std::wstring name = Utf8ToWide(probeFile);
                for (size_t i = 0; i < name.size(); ++i) {
                    const wchar_t c = name[i];
                    if (c == L'"' || c == L'\\') script += L'\\';
                    if (c != L'\r' && c != L'\n') script += c;
                }
                script += L"\"); a.count;";
                tTJSVariant loaded;
                engine->ExecScript(script.c_str(), &loaded, NULL,
                                   TJS_W("m1c-load"), 0);
            } catch (...) {
                reason = "Array.load threw";
            }
        }

        // 经 TJS2 脚本触发宿主「写」：Array.save 会调 TJSCreateTextStreamForWrite。
        // 注意官方 Array 构造函数要求 numparams == 0（tjsArrayNI::Construct），
        // 写 `new Array("x","y")` 会抛 TJS_E_BADPARAMCOUNT —— run #17 的失败根因。
        // 正确写法是无参构造 + add()，这样写出的文件还非空，便于闭环核对。
        if (reason.empty()) {
            try {
                engine->ExecScript(
                    TJS_W("var b = new Array(); b.add(\"galbox\"); b.save(\"m1c_smoke.txt\");"),
                    NULL, NULL, TJS_W("m1c-save"), 0);
            } catch (...) {
                reason = "Array.save threw";
            }
        }
    } catch (...) {
        reason = "tTJS construction threw";
    }
    // 无论中途是否抛异常都要 Release：TJS2 的全局初始化有引用计数，
    // 漏掉会污染后续 Uninstall / 再次启动的状态。
    if (engine) {
        try { engine->Release(); }
        catch (...) { if (reason.empty()) reason = "tTJS::Release threw"; }
    }

    const unsigned readsAfter = galbox::host::ReadCallCount();
    const unsigned writesAfter = galbox::host::WriteCallCount();
    const unsigned readDelta = readsAfter - readsBefore;
    const unsigned writeDelta = writesAfter - writesBefore;

    bool ok = engineOk && writeDelta > 0;
    if (probeFile && *probeFile && readDelta == 0) {
        ok = false;
        reason = "Array.load did not call GalBox host";
    }
    if (!engineOk && reason.empty()) reason = "engine did not run";
    return DupString(MakeResult(ok, reason.c_str(), evalValue,
                                probeFile ? probeFile : "",
                                readDelta, writeDelta));
}

// M2a：执行游戏包内的 .tjs 入口脚本。
// 与 M1c 的 SmokeTest 不同，这里不是 eval 一段写死的表达式，而是
// ① 经宿主读流拿到脚本正文 → ② ExecScript → ③ 脚本里的
// Scripts.execStorage(...) 再经宿主读流加载下一个 .tjs 并递归执行。
// probeExpression 可选：执行完后求值，用来证明被加载脚本里的函数确实可用。
extern "C" char *GalBoxTJS2ExecScript(const char *entryName,
                                      const char *probeExpression) {
    if (!galbox::host::IsInstalled())
        return DupString(MakeExecResult(false, "host not installed",
                                        entryName, probeExpression, -1, 0, 0));
    if (!entryName || !*entryName)
        return DupString(MakeExecResult(false, "empty entry script name",
                                        "", probeExpression, -1, 0, 0));

    const unsigned readsBefore = galbox::host::ReadCallCount();
    // 每次执行入口脚本都视为一次全新启动：官方 Initialize.tjs 会重新
    // addAutoPath，不沿用上一次诊断运行的路径表。
    galbox::host::ClearAutoPaths();
    // 新入口脚本 = 全新启动；上一次保活的引擎（若有）先放掉。
    ReleaseRetainedEngine();
    gActiveEngine = nullptr;
    gLastScriptError.clear();
    gExecStorageCalls = 0;
    gExecStorageAttempts = 0;
    gEvalStorageCalls = 0;
    ResetDiagnostics();
    long long probeValue = -1;
    bool probeRan = false;
    std::string reason;
    tTJS *engine = nullptr;

    const char *stage = "ctor";
    try {
        engine = new tTJS();
        gActiveEngine = engine;
        stage = "register";
        RegisterScriptsClass(engine);
        RegisterStoragesClass(engine);
        RegisterSystemClass(engine);
        RegisterDebugClass(engine);
        RegisterPluginsClass(engine);
        RegisterGalBoxVisualClass(engine);
        RegisterGalBoxSoundClass(engine);
        // M2e-2：先装上 GalBox 的 Layer 骨架（若游戏包里带了），再跑入口脚本。
        // 商业游戏通常自带官方原生 Layer 语义，这里只是过渡兜底。
        // M99：引擎就绪后接上类名解析钩子。
        gCompatEngine = engine;
        TJS::GalBoxClassResolveHook = GalBoxResolveClassByName;

        LoadEngineShim(engine);

        // M79：魔改版 KAG 的额外全局默认值。
        //
        // 真包 system/ 下的脚本是发行商改过的版本（柚子社的 system.tjs 会
        // 裸读 selectFontDoUserSelect 这类全局开关），而 GalBox 为了启动链
        // 可预测，system/ 一律用内置骨架，游戏自加的同名脚本不生效。结果
        // 游戏脚本一读就是 "Member ... does not exist"，整个启动链停在第
        // 22 个脚本。这里在入口脚本之前把已知的 vendor 开关写进 global。
        //
        // 必须用**赋值**而不是先读后判：TJS2 里读缺失成员会抛，赋值才会
        // 创建成员。写在入口脚本之前，是因为 Initialize 之后 global 已经被
        // Config 等内容填满，改起来风险更大。
        {
            static const tjs_char kCompat[] = TJS_W(
                "try { global.selectFontDoUserSelect = true; } catch(e) {}\n"
                // M82：motionplayer 插件原生注册的 Motion 全局。真包 startup.tjs
                // 第一行就 Plugins.link("motionplayer.dll")，随后裸读 Motion.Player
                // 和 Motion.D3DAdaptor。iOS 没有这个 dll，这里给一个纯数据替身：
                // 不带 D3DAdaptor（typeof 得 "undefined"，KAG 会走非 D3D 分支），
                // Player 提供 useD3D 等可写字段，动效播放本身直接丢弃。
                // M86：PreRenderFontEx 是「把字形预渲染成位图」的可选加速类，
                // 真包 sysscn/PreRenderFontEx.tjs 依赖 textrender 插件的原生实现，
                // 加载出来只剩十几个成员，custom.tjs 一调 AddAlias 就 member-not-found。
                // 这里先放一个空实现占住 global.PreRenderFontEx：脚本里都是
                // 「typeof 未定义才加载」，于是游戏那份实现被跳过，行为退化成
                // 普通字体渲染 —— 视觉上无损，只是少了个性能优化。
                "global.PreRenderFontEx = %[];\n"
                "global.PreRenderFontEx.AddAlias = function(face, cb) {};\n"
                "global.PreRenderFontEx.AddFont = function(a,b,c,d,e) {};\n"
                "global.PreRenderFontEx.AddTrueTypeFont = function(a,b,c) {};\n"
                "global.PreRenderFontEx.MakeFontInfoTable = function(a,b) { return %[]; };\n"
                "global.PreRenderFontEx.SetFontComment = function(a,b) {};\n"
                "global.PreRenderFontEx.getFontFaceList = function() { return []; };\n"
                // M100：console 是 Kirikiri 的调试控制台对象，真包 MainWindow.tjs
                // 直接 `console.log`、`console.visible = false`，缺了整段就断。
                "global.console = %[];\n"
                "global.console.log = function(s) {};\n"
                "global.console.clear = function() {};\n"
                "global.console.show = function() {};\n"
                "global.console.hide = function() {};\n"
                "global.console.open = function() {};\n"
                "global.console.close = function() {};\n"
                "global.console.popup = function(s) { System.inform(s); };\n"
                "global.console.visible = false;\n"
                "global.console.zoom = 100;\n"
                "global.console.setZoom = function(a,b,c) { return 0; };\n"
                "global.console.bringToFront = function(a,b,c) { return 0; };\n"
                "global.console.focus = function(a,b,c) { return 0; };\n"
                "global.console.setFont = function(a,b,c) { return 0; };\n"
                "global.console.beginUpdate = function(a,b,c) { return 0; };\n"
                "global.console.endUpdate = function(a,b,c) { return 0; };\n"
                "try { Debug.console = global.console; } catch(e) {}\n"
                // M116：csvParser.dll 插件的 TJS 替身。真包 system/UILoader.tjs
                // 的用法是 `Plugins.link("csvParser.dll"); var p = new CSVParser();
                // p.initStorage(path); while((l = p.getNextLine()) !== void)`，
                // 用来读 ui/*.csv 建界面。我们 Plugins.link 一律返回成功但类
                // 不存在，于是 UILoader 直接 member-not-found，把 main/custom
                // 那条「真正开始游戏」的链断掉。
                "try { global.__gbCSV = void; global.__gbCSV_i = 0; } catch(e) {}\n"
                // M195：必须是 **class**，不能是 function。TJS2 的 `new`
                // 只接受类；对函数对象做 VM_NEW 直接 TJS_E_INVALIDTYPE
                // （自验实测 UILoader.loadConfigFile 就死在 `new CSVParser()`）。
                // M195：getNextLine 必须返回**字段数组**，不是整行字符串。
                // 真包 UILoader 拿到行之后直接取 line[0]/line[1]/... 当
                // type/name/x/y/w/h 用；回字符串时 line[0] 是单个字符，
                // 于是 uiloadParse 出来的 UI 是空的，uiloadGetRect 全 void，
                // yuzu_touchui.tjs:73 的 `with(arrowRect) .ox += .w` 就炸
                // 「(void) to Object」，整条 react/AfterInit 链断在这里。
                "global.__gbSplitCSV = function(s) {\n"
                " var out = [], cur = \"\", q = false, i = 0, n = s.length;\n"
                " while(i < n) {\n"
                "  var c = s.substr(i, 1);\n"
                "  if(q) {\n"
                "   if(c == \"\\\"\") {\n"
                "    if(i + 1 < n && s.substr(i + 1, 1) == \"\\\"\") { cur += \"\\\"\"; i += 2; continue; }\n"
                "    q = false; i++; continue;\n"
                "   }\n"
                "   cur += c; i++; continue;\n"
                "  }\n"
                "  if(c == \"\\\"\") { q = true; i++; continue; }\n"
                "  if(c == \",\") { out.push(cur); cur = \"\"; i++; continue; }\n"
                "  cur += c; i++;\n"
                " }\n"
                " out.push(cur);\n"
                " return out;\n"
                "};\n"
                "class GbCSVParser {\n"
                " function GbCSVParser() { this.lines = void; this.i = 0; this.currentLineNumber = 0; }\n"
                " function initStorage(p) {\n"
                "  this.lines = []; this.i = 0; this.currentLineNumber = 0;\n"
                "  try {\n"
                "   var t = Storages.readText(p);\n"
                "   if(t === void) return;\n"
                "   var raw = (t + \"\").split(\"\\n\");\n"
                "   for(var k = 0; k < raw.count; k++) {\n"
                "    var ln = raw[k];\n"
                "    if(ln.length > 0 && ln.substr(ln.length - 1, 1) == \"\\r\")\n"
                "     ln = ln.substr(0, ln.length - 1);\n"
                "    this.lines.push(ln);\n"
                "   }\n"
                "  } catch(e) {}\n"
                " }\n"
                // M195：真包 system/UILoader.tjs 里 `class UIListParser extends
                // CSVParser`，它只重写 doLine(fields)，**读文件与切行全在基类**。
                // 基类少了 parseStorage，UIListParser.parseStorage 里那句
                // `CSVParser.parseStorage(...)` 就被 missing 吞掉，一行都不喂，
                // 于是所有 UI（touchuibar/dialog/window/title）解析结果为空。
                " function parseStorage(p) {\n"
                "  this.currentLineNumber = 0;\n"
                "  var t = Storages.readText(p);\n"
                "  if(t === void) return;\n"
                "  var raw = (t + \"\").split(\"\\n\");\n"
                "  for(var k = 0; k < raw.count; k++) {\n"
                "   var ln = raw[k];\n"
                "   if(ln.length > 0 && ln.substr(ln.length - 1, 1) == \"\\r\")\n"
                "    ln = ln.substr(0, ln.length - 1);\n"
                "   this.currentLineNumber = k + 1;\n"
                "   if(ln == \"\") continue;\n"
                "   this.doLine(global.__gbSplitCSV(ln));\n"
                "  }\n"
                " }\n"
                " function doLine(fields) { }\n"                " function getNextLine() {\n"
                "  if(this.lines === void) return void;\n"
                "  while(this.i < this.lines.count) {\n"
                "   var ln = this.lines[this.i++];\n"
                "   this.currentLineNumber = this.i;\n"
                "   if(ln == \"\") continue;\n"
                "   return global.__gbSplitCSV(ln);\n"
                "  }\n"
                "  return void;\n"
                " }\n"
                "}\n"
                "try { if(typeof global.CSVParser == \"undefined\")"
                " global.CSVParser = GbCSVParser; } catch(e) {}\n"


                // M195：Kirikiri 原生 System 的绘制线程数。真包
                // main/yuzu_touchui.tjs:294 `System.drawThreadNum != 1`
                // 缺成员直接抛，触屏 UI 建到一半就断。单线程渲染口径 = 1。
                "try { System.drawThreadNum = 1; } catch(e) {}\n"
                "try { System.screenDensity = 1; } catch(e) {}\n"
                "try { System.displayRotate = 0; } catch(e) {}\n"
                "try { global.Motion = %[ \"Player\" => %[ \"useD3D\" => 1,"
                " \"useD3DAdaptor\" => 0, \"contrast\" => 1.0,"
                " \"setZoom\" => function(v) { return 0; },"
                " \"getZoom\" => function() { return 1.0; },"
                " \"setPitch\" => function(v) { return 0; },"
                " \"setSpeed\" => function(v) { return 0; } ] ]; } catch(e) {}\n"
                // M195：motionplayer.dll 还会注册 Motion.ResourceManager（运动
                // 资源缓存）。真包 system/motion.tjs 的 MotionResourceManager
                // 构造函数里就是 `new Motion.ResourceManager(prefix, cacheSize)`，
                // 缺了它 = 对 void 做 VM_NEW，整条 system/Initialize.tjs 在这里
                // 断掉（自验实测：[callvoid] fn=MotionResourceManager mode=NEW）。
                // 给一个纯数据替身：缓存不做事，加载/卸载返回成功，动效本身
                // 不播 —— 与「不做 E-mote」的既定口径一致，但启动链不再断。
                "class GbMotionResourceManager {\n"
                " function GbMotionResourceManager(prefix, cacheSize) {\n"
                "  this.prefix = prefix; this.cacheSize = cacheSize; }\n"
                " function load(p) { return 0; }\n"
                " function unload(p) { return 0; }\n"
                " function addRef(p) { return 0; }\n"
                " function release(p) { return 0; }\n"
                " function clearCache() { return 0; }\n"
                " function getCacheSize() { return 0; }\n"
                " function setCacheSize(v) { return 0; }\n"
                " function isLoaded(p) { return false; }\n"
                "}\n"
                "try { if(typeof global.Motion.ResourceManager == \"undefined\")"
                " global.Motion.ResourceManager = GbMotionResourceManager; } catch(e) {}\n"
                // M196：psbfile.dll 插件的 TJS 替身。真包 system/psdlayer.tjs
                // 的 loadPIMG 走 `new PSBFile(); psb.load(storage); psb.root`，
                // 再遍历 root.layers 建 UI 图层。原生 PSB 解析在 C++ 侧
                // Storages.parsePSB 完成（返回 root Dictionary），这里只做薄封装。
                // usePSBFile() 是 `if(typeof PSBFile != "Object") Plugins.link(...)`，
                // class 的 typeof 是 "Object"，所以注册成 class 后不会再 link。
                "class GbPSBFile {\n"
                " function GbPSBFile() { this.root = void; this._storage = void; }\n"
                " function load(p) {\n"
                "  try {\n"
                "   var r = Storages.parsePSB(p);\n"
                "   if(r === void) return false;\n"
                "   this.root = r;\n"
                "   this._storage = p;\n"
                "   return true;\n"
                "  } catch(e) { return false; }\n"
                " }\n"
                "}\n"
                "try { if(typeof global.PSBFile == \"undefined\")"
                " global.PSBFile = GbPSBFile; } catch(e) {}\n");
            try {
                try {
                    engine->ExecScript(kCompat, NULL, NULL, TJS_W("GalBoxCompat"), 0);
                } catch (TJS::eTJS &eCompat) {
                    std::fprintf(stderr, "[compat-fail] %ls\n",
                        (const wchar_t*)eCompat.GetMessage().c_str());
                    throw;
                } catch (...) {
                    std::fprintf(stderr, "[compat-fail] (unknown)\n");
                    throw;
                }
                // M128：KAGEX 的 uibase 替身默认关闭（见 GalBoxWindow.tjs 里
                // __gbUiStubOn 的说明）。排查 UI 链时用 GALBOX_UI_STUB=1 打开。
                // M195：真运行开关。游戏自己的 Conductor 继承 KAGParser
                // （Conductor.tjs: `BaseConductorExtendClass = KAGParser`），
                // loadScenario 只有 __scLoadEnabled/__galboxAutoLoad/兼容模式
                // 三者之一为真时才真解析。跑真游戏必须打开，否则剧本一行不读。
                if (std::getenv("GALBOX_AUTOLOAD")) {
                    engine->ExecScript(TJS_W("global.__galboxAutoLoad = 1;"),
                                       NULL, NULL, TJS_W("GalBoxAutoLoad"), 0);
                }
                if (std::getenv("GALBOX_UI_STUB")) {
                    engine->ExecScript(TJS_W("global.__gbUiStubOn = 1;"), NULL, NULL,
                                       TJS_W("GalBoxUiStubOn"), 0);
                }
                if (std::getenv("GALBOX_OP_RING")) {
                    try {
                        tTJSVariant v;
                        engine->EvalExpression(TJS_W("typeof Debug.console"), &v,
                            NULL, TJS_W("c1"), 0);
                        std::fprintf(stderr, "[compat] typeof Debug.console=%ls\n",
                            (const wchar_t*)v.GetString());
                        tTJSVariant v2;
                        engine->EvalExpression(TJS_W("typeof Debug.console.setZoom"), &v2,
                            NULL, TJS_W("c2"), 0);
                        std::fprintf(stderr, "[compat] typeof Debug.console.setZoom=%ls\n",
                            (const wchar_t*)v2.GetString());
                    } catch(...) { std::fprintf(stderr, "[compat] chk threw\n"); }
                }
                if (std::getenv("GALBOX_BC_DBG")) {
                    tTJSVariant chk;
                    engine->EvalExpression(
                        TJS_W("typeof global.selectFontDoUserSelect"), &chk,
                        NULL, TJS_W("GalBoxCompatCheck"), 0);
                    std::fprintf(stderr, "[compat] typeof=%ls global=%p\n",
                                 (const wchar_t*)chk.GetString(),
                                 (void*)engine->GetGlobalNoAddRef());
                }
            } catch (...) {
                if (std::getenv("GALBOX_BC_DBG") || std::getenv("GALBOX_COMPAT_DBG"))
                    std::fprintf(stderr, "[compat] inject threw\n");
            }
        }

        stage = "entry";
        std::wstring entryW = Utf8ToWide(entryName);
        ttstr entry(entryW.c_str());
        iTJSTextReadStream *st = TJSCreateTextStreamForRead(entry, ttstr());
        if (!st) {
            reason = "cannot open entry script";
        } else {
            tTJSString body;
            try {
                st->Read(body, 0);
                st->Destruct();
            } catch (...) {
                try { st->Destruct(); } catch (...) {}
                reason = "failed to read entry script";
            }
            if (reason.empty()) {
                try {
                    engine->ExecScript(body.c_str(), NULL, NULL,
                                       entry.c_str(), 0);
                } catch (...) {
                    CaptureCurrentException();
                    // 优先级：脚本自己 throw 的正文 > execStorage 的定位串 >
                    // TJS 引擎消息 > 兜底。早期只有最后一项，等于把根因藏起来。
                    if (!gFatalException.empty()) reason = gFatalException;
                    else if (!gLastScriptError.empty()) reason = gLastScriptError;
                    else if (!gFatalMessage.empty()) reason = gFatalMessage;
                    else reason = "exception while executing entry script";
                }
                // 注意：执行成功时**不要**再用 gLastScriptError 兜底。脚本自己
                // try/catch 吞掉的失败会把它留在那里，拿它当 reason 会把「脚本
                // 主动容错」误报成「整体失败」。它单独走 JSON 的 lastScriptError。
            }
        }

        // 🔴 M2e-47 宿主空闲泵：入口脚本成功收尾后，若 conductor 还有被
        // -5 后回し挂起的标签，补一拍 idle 分发（扮演官方主事件循环）。
        // typeof 守卫：m1/m2a/m2b 等前 KAG 时代的链没有 kag，泵必须静默
        // 跳过。泵里的 fatal（如挂起 ch 走 processCh 撞上缺成员）照常走
        // CaptureCurrentException → fatal/lastScriptError/fatalLine 字段，
        // ok=false —— 上层判据按「タグ : ch (」口径识别。
        if (reason.empty() && gIdlePumpEnabled) {
            try {
                // ⚠️ 守卫必须用 typeof 软访问：TJS2 里直接读缺失的全局成员
                // （global.kag !== void / kag.conductor）会真抛
                // `Member "kag" does not exist` —— run 44883210035 与
                // 44883670820 两轮红都在同一处实测了这一点。typeof 是唯一
                // 的软访问（官方 Initialize.tjs:232 同款写法），缺失时返回
                // "undefined"。
                //
                // M2e-49：单拍升级为**有界 8 拍事件循环** —— step>0 的
                // acs 等待会让单拍泵停在队列中途（ch 之后够不到 l）；每拍
                // 一次 timerCallback = 官方语义里「定时器到点/空闲重发」，
                // status=mStop（シナリオ終了收尾）或 8 拍封顶退出。某拍抛
                // 错（实测停点）照常向上传播走 CaptureCurrentException。
                static const char *kIdlePumpSnippet =
                    "if((typeof global.kag) != \"undefined\") {"
                    // M3l：headless 自动推进。真机由玩家点击驱动，测试里没有
                    // 点击事件，`[l]`（status=mWait）和 `[s]`（status=mStop 且
                    // kag.inSleep=true）都会把剧情停死，first.ks 尾部永远到不了。
                    // 开关只在夹具探针里打开（global.__galboxAutoAdvance=1），
                    // 真实运行时不存在这个 global，行为与玩家未点击一致。
                    " var am = ((typeof global.__galboxAutoAdvance) != \"undefined\""
                    " && global.__galboxAutoAdvance == 1) ? 1 : 0;"
                    // 真机每帧只补 8 拍的「空闲分发」；headless 没有下一帧，
                    // 只有一次 ExecScript，所以自动推进模式下把单帧拍数放大，
                    // 否则播到第 8 个字符（ch）就停住 —— 实测 bg 之后就走不动。
                    // M7：300 拍只够 13 句对白（一帧一步）。181 句要 3 000+ 拍，
                    // 这里按「一部剧本跑到底」给足，仍由 while(round < 1600) 兜底。
                    " var beatMax = am == 1 ? 20000 : 8;"
                    " var round = 0;"
                    // M14：分段后一次 process 只走一句，轮数要够全本（scn005 664 节点）。
                    " while(round < 1600) {"
                    " var b = 0;"
                    // M13：只驱动 mRun。以前写的是 `status != 0`，于是 [l] / [s]
                    // 把导体按进 mWait / mStop 之后，内层循环照样往下推 —— 玩家
                    // 不点也会一路播完 181 句（267 帧就是这么来的）。
                    " while(b < beatMax && kag.conductor.status == kag.conductor.mRun) {"
                    " try { kag.conductor.timerCallback(); }"
                    " catch(e) { throw new Exception(\"beat\" + b + \" | \""
                    " + e.message + \" | TRACE: \" + ((typeof e.trace) != "
                    "\"undefined\" ? e.trace : \"none\")); }"
                    " b++;"
                    " }"
                    // M14：剧情分段 —— 导体停住时先问宿主「还有下一句吗」，
                    // 有就再 process 一段；真机点一下走一句，夹具的自动推进
                    // 也走这条（每轮补一句）。
                    " if(am == 1"
                    " && (typeof kag.mainConductor._scnActive) != \"undefined\""
                    " && kag.mainConductor._scnActive == 1"
                    " && kag.mainConductor._scnSegEnd == 0"
                    " && kag.conductor.status != kag.conductor.mRun) {"
                    " var segFeed = 0;"
                    " try { var sn = kag.mainConductor._scnSegPlay();"
                    " if(sn !== void && sn > 0) segFeed = 1; } catch(esg) {}"
                    " if(segFeed == 1) { round++; continue; }"
                    " }"
                    " if((typeof global.__galboxAutoAdvance) != \"undefined\""
                    " && global.__galboxAutoAdvance == 1"
                    " && kag.conductor.status != kag.conductor.mRun) {"
                    // status=mWait → 官方 onPrimaryClick 会 trigger('click')；
                    // status=mStop → 只有 processGo 能重新 run（[s] 的语义）。
                    " if(kag.conductor.status == kag.conductor.mWait) {"
                    // [l]/[r] 走 waitClick，点击信号能解；[wait time=…] 走
                    // waitWithTimeOut，同步泵里时钟不走，点击也解不开 ——
                    // 兜底直接 run() 把它跳过。
                    " kag.onPrimaryClick();"
                    " if(kag.conductor.status != kag.conductor.mRun) kag.conductor.run();"
                    " } else kag.processGo();"
                    " round++; continue;"
                    " }"
                    " break;"
                    " }"
                    " }";
                std::wstring pump = Utf8ToWide(kIdlePumpSnippet);
                engine->ExecScript(pump.c_str(), NULL, NULL,
                                   TJS_W("m2e47-idle-pump"), 0);
            } catch (...) {
                CaptureCurrentException();
                reason = "idle pump raised while processing a pending tag";
            }
        }

        if (reason.empty() && probeExpression && *probeExpression) {
            try {
                std::wstring expr = Utf8ToWide(probeExpression);
                tTJSVariant r;
                engine->EvalExpression(expr.c_str(), &r, NULL,
                                       TJS_W("m2a-probe"), 0);
                probeValue = static_cast<long long>(r.AsInteger());
                probeRan = true;
            } catch (...) {
                CaptureCurrentException();
                reason = "probe expression threw (loaded script functions unavailable?)";
            }
        }
    } catch (...) {
        reason = std::string("tTJS construction threw @") + stage;
    }
    // M2i 尸检探针：只在失败后跑，且引擎还活着。整段脚本自己吞掉每个子探针
    // 的异常，任何一条 throw 都记成 "THROW:<message>"，不会把尸检本身炸掉。
    if (!reason.empty() && engine) {
        static const char *kKagDiagSnippet =
            "global.__galbox_kagdiag = \"\";"
            "var d = \"kag=\" + (typeof kag);"
            "try {"
            " d = d + \";conductor=\" + (typeof kag.mainConductor);"
            " d = d + \";status=\" + kag.mainConductor.status;"
            " d = d + \";handlers=\" + (typeof kag.mainConductor.handlers);"
            " d = d + \";handlers_void=\" + (kag.mainConductor.handlers === void);"
            " try { d = d + \";h_ch=\" + (typeof kag.mainConductor.handlers[\"ch\"]); }"
            " catch(e) { d = d + \";h_ch=THROW:\" + e.message; }"
            " try { d = d + \";h_l=\" + (typeof kag.mainConductor.handlers[\"l\"]); }"
            " catch(e) { d = d + \";h_l=THROW:\" + e.message; }"
            " try { d = d + \";mw=\" + (typeof kag.mainWindow); }"
            " catch(e) { d = d + \";mw=THROW:\" + e.message; }"
            // M2i-2：ch 句柄存在但 typeof 是 Object，说明「找不到成员」不是发生在
            // 字典查表，而是发生在 handler 体内。用假 elm 直接调一次，把真实
            // 异常正文记下来；同时把 ch 体里会碰到的几个成员类型列出来。
            " try { d = d + \";acs=\" + (typeof actualChSpeed); }"
            " catch(e) { d = d + \";acs=THROW:\" + e.message; }"
            " try { d = d + \";current=\" + (typeof current); }"
            " catch(e) { d = d + \";current=THROW:\" + e.message; }"
            " try { d = d + \";processCh=\" + (typeof current.processCh); }"
            " catch(e) { d = d + \";processCh=THROW:\" + e.message; }"
            " try {"
            "  var fe = %[tagname : \"ch\", text : \"X\"];"
            "  var r = kag.mainConductor.handlers[\"ch\"](fe);"
            "  d = d + \";call_ch=ok:\" + r;"
            " } catch(e) { d = d + \";call_ch=THROW:\" + e.message; }"
            // M2i-3：直接调用成功 ⇒ handler 没问题。真路径的差别只有两点：
            // (1) 句柄先存进**局部变量**再调；(2) 经由 Conductor.onTag 派发。
            // 分开测，才能判断是闭包赋值丢 ObjThis 还是 onTag 内部另有缺口。
            " try {"
            "  var h1 = kag.mainConductor.handlers[\"ch\"];"
            "  var fe2 = %[tagname : \"ch\", text : \"Y\"];"
            "  var r1 = h1(fe2);"
            "  d = d + \";local_h=ok:\" + r1;"
            " } catch(e) { d = d + \";local_h=THROW:\" + e.message; }"
            " try {"
            "  var fe3 = %[tagname : \"ch\", text : \"Z\"];"
            "  var r2 = kag.mainConductor.onTag(fe3);"
            "  d = d + \";via_ontag=ok:\" + r2;"
            " } catch(e) { d = d + \";via_ontag=THROW:\" + e.message; }"
            // M2i-4：泵跑的是 kag.conductor，尸检一直看的是 kag.mainConductor。
            // 两者若不是同一个对象，之前「handlers 健康」的结论就与泵无关。
            " try { d = d + \";same=\" + (kag.conductor === kag.mainConductor); }"
            " catch(e) { d = d + \";same=THROW:\" + e.message; }"
            " try { d = d + \";c_handlers=\" + (typeof kag.conductor.handlers); }"
            " catch(e) { d = d + \";c_handlers=THROW:\" + e.message; }"
            " try { d = d + \";c_h_ch=\" + (typeof kag.conductor.handlers[\"ch\"]); }"
            " catch(e) { d = d + \";c_h_ch=THROW:\" + e.message; }"
            " try {"
            "  var fe4 = %[tagname : \"ch\", text : \"W\"];"
            "  var r4 = kag.conductor.onTag(fe4);"
            "  d = d + \";c_ontag=ok:\" + r4;"
            " } catch(e) { d = d + \";c_ontag=THROW:\" + e.message; }"
            // M2i-5：真路径唯一没被复现的变量是「tag 对象来自解析器」。用
            // getNextTag() 拿一个真对象，先记它的类型/标签名/正文类型，再交给
            // onTag 派发；失败就地把 message 记下来。
            " try {"
            "  var nobj = kag.mainConductor.getNextTag();"
            "  if(nobj === void) { d = d + \";next=void\"; }"
            "  else {"
            "   d = d + \";next_tag=\" + nobj.tagname;"
            "   d = d + \",next_text=\" + (typeof nobj.text);"
            "   try { var rr = kag.mainConductor.onTag(nobj); d = d + \",next_disp=ok:\" + rr; }"
            "   catch(e2) { d = d + \",next_disp=THROW:\" + e2.message; }"
            "  }"
            " } catch(e) { d = d + \";next=THROW:\" + e.message; }"
            // M2i-6：真路径的 tag 来自 KAGParser 骨架的队列（gp44/45/49），
            // 不是解析器的真实输出。把队列指针倒回「下一条是 ch」，再用队列
            // 生产的对象派发；同时把 ch 体依赖的 MainWindow 状态一并记下来。
            " try { d = d + \";st_upd=\" + kag.updateBeforeCh + \",st_acs=\" + kag.actualChSpeed"
            " + \",st_cur=\" + (typeof kag.current) + \",st_wb=\" + kag.currentWithBack; }"
            " catch(e) { d = d + \";st=THROW:\" + e.message; }"
            " try {"
            "  kag.conductor.gp44Left = 1; kag.conductor.gp45Left = 0; kag.conductor.gp49Left = 0;"
            "  var o2 = kag.conductor.getNextTag();"
            "  d = d + \";o2=\" + o2.tagname;"
            "  var r5 = kag.conductor.handlers[o2.tagname](o2);"
            "  d = d + \";ch_real=ok:\" + r5;"
            " } catch(e) { d = d + \";ch_real=THROW:\" + e.message; }"
            // M2i-7：把队列倒回 ch，然后**直接重放 timerCallback()**（泵调用的
            // 就是它）。如果这里能复现 `Member "ch"`，就说明差异在 timerCallback
            // 内部的上下文/状态，而不是 handler 或字典。
            " try {"
            "  kag.conductor.gp44Left = 1; kag.conductor.gp45Left = 0; kag.conductor.gp49Left = 0;"
            "  kag.conductor.status = 1;"
            "  var tc = kag.conductor.timerCallback();"
            "  d = d + \";tc=ok:\" + tc;"
            " } catch(e) { d = d + \";tc=THROW:\" + e.message; }"
            // M2i-8：-5 分支（updateBeforeCh）会 oneshot.trigger() 同步回调
            // timerCallback。单独测 trigger，判断是不是这条重入路径把 this
            // 或闭包上下文弄丢。
            " try { kag.conductor.oneshot.trigger(); d = d + \";trig=ok\"; }"
            " catch(e) { d = d + \";trig=THROW:\" + e.message; }"
            "} catch(e) { d = d + \";OUTER=THROW:\" + e.message; }"
            "try { d = d + \";cur=\" + (typeof kag.current); } catch(e) { d = d + \";cur=THROW\"; }"
            "try { d = d + \";kn=\" + (typeof kag.names); } catch(e) { d = d + \";kn=THROW\"; }"
            "try { d = d + \";cn=\" + (typeof kag.current.names); } catch(e) { d = d + \";cn=THROW\"; }"
            "try { d = d + \";cnu=\" + (kag.current.names === void); } catch(e) { d = d + \";cnu=THROW\"; }"
            "try { d = d + \";imgs=\" + kag.mainConductor.__imgSeen; } catch(e) { d = d + \";imgs=THROW\"; }"
            "try { d = d + \";tt=\" + kag.mainConductor.__tagTrace; } catch(e) { d = d + \";tt=THROW\"; }"
            "global.__galbox_kagdiag = d;";
        try {
            std::wstring w = Utf8ToWide(kKagDiagSnippet);
            engine->ExecScript(w.c_str(), NULL, NULL, TJS_W("m2i-kag-diag"), 0);
            tTJSVariant r;
            engine->EvalExpression(TJS_W("global.__galbox_kagdiag"), &r, NULL,
                                   TJS_W("m2i-kag-diag-read"), 0);
            ttstr s(r);
            gKagDiag = WideToUtf8(s.c_str());
        } catch (...) {
            if (gKagDiag.empty()) {
                std::string why = "kagDiag itself threw";
                try { throw; }
                catch (const TJS::eTJSScriptError &e) {
                    why += ":" + WideToUtf8(e.GetMessage().c_str());
                } catch (...) { why += ":?"; }
                gKagDiag = why;
            }
        }
    }
    ClearEngineScopedDiagnostics();
    if (engine) {
        if (gRetainEngineAfterExec) {
            // 保活：不 Release，交给 AdvanceTap 继续用。
            ReleaseRetainedEngine();
            gRetainedEngine = engine;
            engine = nullptr;
        } else {
            try { engine->Release(); }
            catch (...) { if (reason.empty()) reason = "tTJS::Release threw"; }
        }
    }
    // M246：保活引擎时**不能**把 gActiveEngine 清空。
    // 生命周期原本是「ExecScript 返回 → gActiveEngine=nullptr」，可引擎是
    // 保活的（后续 AdvanceTap / 探针 / 播放都跑在 gRetainedEngine 上），
    // 于是那之后所有原生方法（Scripts.eval / execStorage / Storages.*）
    // 都走进 `if(!gActiveEngine) return TJS_E_FAIL`，TJS2 把它翻成
    // `Unknown failure : FFFFFFFF`。真包标题画面的 [title_bg] 就是死在这里：
    // world.tjs 的 _getImageName 走 Scripts.eval 求值图片名，拿到 E_FAIL
    // 直接「致命的なエラー」，整张标题图进不了层。
    gActiveEngine = gRetainedEngine;

    const unsigned readDelta = galbox::host::ReadCallCount() - readsBefore;
    bool ok = reason.empty();
    if (probeExpression && *probeExpression && !probeRan) ok = false;
    return DupString(MakeExecResult(ok, reason.c_str(), entryName,
                                    probeExpression, probeValue,
                                    readDelta, gExecStorageCalls));
}

// M3m：外部点击推进。pre-setup（SetRetainEngine(1) + ExecScript）之后，
// 每次玩家点击调用一次：等到 mWait 用官方 onPrimaryClick（内部 trigger('click')），
// 停在 mStop（[s]）用 kag.processGo()，然后补 8 拍让画面跟上。
extern "C" void GalBoxTJS2SetRetainEngine(int on) {
    gRetainEngineAfterExec = on != 0;
    if (!gRetainEngineAfterExec) ReleaseRetainedEngine();
}

extern "C" char *GalBoxTJS2AdvanceTap(void);

// M26：最近一次点击的返回串（测试与诊断用；AdvanceTap / TapAt 都会更新）。
static std::string gLastTapText;

// ⚠️ 返回值是**新分配的**（与 AdvanceTap 同一个约定），调用方必须 Free。
// 以前这里直接 return gLastTapText.c_str()，返回的是 std::string 的内部缓冲；
// 调用方按惯例 GalBoxTJS2Free() 一下就 free 了别人的堆块 —— 症状是随机的
// "malloc(): unaligned tcache chunk detected"，而且只在特定剧本跑过之后出现
// （M61 在 ksimini 上 1/3 概率复现）。这类「返回借用指针但接口长得像返回
// 拥有指针」的错配，代码读起来完全正常，只能靠约定兜住。
extern "C" const char *GalBoxTJS2LastTap(void) { return DupString(gLastTapText); }


// ---- M129f：宿主侧对白兜底渲染 --------------------------------------------
// 现状（M129f 实测）：解析器把正文按**逐字 `ch` 标签**发出去了（一次真包
// 3454 个字），但 KAGEX 的 MessageLayer 状态机在我们骨架上跑不出字
// （textOps 只有标题按钮那两笔）。在「能看见正文」这个判据上，不能等那套
// 状态机全部对齐 —— 这一段直接按宿主的视觉层画：一句话一帧，自动折行，
// 压在已有的半透明对话框底板上。
// 只做「看得见」，不做排版保真：字号/边距/颜色都是宿主的常量，行高固定。
static void GbWrapJp(const std::string &text, double size, double maxw,
                      std::vector<std::string> &out) {
    std::string line;
    double w = 0;
    for (std::size_t i = 0; i < text.size(); ) {
        unsigned char c = (unsigned char)text[i];
        std::size_t len = 1;
        double cw = size * 0.5;                 // 半角按 0.5 em
        if (c >= 0xE0) { len = 3; cw = size; }   // 全角（CJK）按 1 em
        else if (c >= 0xC0) { len = 2; cw = size * 0.5; }
        if (c == '\n') { out.push_back(line); line.clear(); w = 0; i += 1; continue; }
        if (w + cw > maxw && !line.empty()) { out.push_back(line); line.clear(); w = 0; }
        line.append(text, i, len);
        w += cw;
        i += len;
    }
    if (!line.empty() || out.empty()) out.push_back(line);
}

// M273：通用「宿主直画面板」。
//
// 骨架里 `new Layer(...)` + `drawText` 这条路在快照里留不下任何痕迹（实测：
// 层建了、几何对了，ops 永远是空的），所以菜单、存档槽、历史这些面板在
// 真机上一个字都不显示。做法改成「TJS 只描述，宿主来画」：
//
//   GalBoxVisual.note("@@ui:panel=480x568;52;菜单;存档;读档;…")
//     ^宽度x高度        ^行高 ^标题  ^各行正文（`;` 分隔，空串＝隐藏面板）
//
// 命中判定仍在 TJS（它是唯一知道每个动作的对象），宿主只负责让它可见。
static std::string gUiPanelW = "480";
static std::string gUiPanelH = "0";
static std::string gUiPanelRow = "44";
static std::string gUiPanelTop = "16";
static std::string gUiPanelTitle;
static std::vector<std::string> gUiPanelLines;

static void GbUiPanelParse(const std::string &payload) {
    gUiPanelLines.clear();
    gUiPanelTitle.clear();
    if (payload.empty() || payload == "0") { gUiPanelH = "0"; return; }
    std::vector<std::string> parts;
    std::string cur;
    for (char ch : payload) {
        if (ch == ';') { parts.push_back(cur); cur.clear(); }
        else cur.push_back(ch);
    }
    parts.push_back(cur);
    // 格式：`宽x高;行高;首行 y;标题;行1;行2;…`
    // 「首行 y」必须和 TJS 的命中矩形用同一个起点，否则会出现
    // 「画在这儿、点在那儿」——面板看得见却点不中。
    if (parts.size() < 4) { gUiPanelH = "0"; return; }
    const std::string &size = parts[0];
    const std::size_t xpos = size.find('x');
    if (xpos != std::string::npos) {
        gUiPanelW = size.substr(0, xpos);
        gUiPanelH = size.substr(xpos + 1);
    }
    gUiPanelRow = parts[1];
    gUiPanelTop = parts[2];
    gUiPanelTitle = parts[3];
    for (std::size_t i = 4; i < parts.size(); ++i) gUiPanelLines.push_back(parts[i]);
}

static void GbUiPanelSync() {
    const double w = std::atof(gUiPanelW.c_str());
    const double h = std::atof(gUiPanelH.c_str());
    const double rowH = std::max(20.0, std::atof(gUiPanelRow.c_str()));
    const bool open = (w > 0 && h > 0 && !(gUiPanelLines.empty() && gUiPanelTitle.empty()));
    // M288：**关面板不许建层**。以前 `@@ui:panel=0` 也会走「没有层就现建一个」，
    // 于是空场景里凭空多出一个 480×0 的层（M1v 自测「install 前快照为空」
    // 直接被判失败，CI 出包链路卡在这儿）。没有层就直接返回。
    if (!open && gMenuPanelGid < 0) return;
    if (gMenuPanelGid < 0 || gVisual.layers.find(gMenuPanelGid) == gVisual.layers.end()) {
        VisualLayer p;
        p.id = gVisual.nextId++;
        p.parent = -1;
        p.seq = gVisual.seq++;
        gVisual.layers[p.id] = p;
        gMenuPanelGid = p.id;
    }
    VisualLayer &P = gVisual.layers[gMenuPanelGid];
    P.left = (gVisual.width - w) / 2;
    P.top = (gVisual.height - h) / 2;
    P.width = w; P.height = h;
    P.opacity = 250;
    P.visible = open;
    // M287：面板层是复用同一个 id，而层序 seq 是创建时定下的 —— 立绘/背景
    // 后建就把面板压在下面（截图里人物直接透在面板上）。每次打开都重新排到
    // 最前，玩家看到的就是「面板盖住画面」。
    if (open) P.seq = gVisual.seq++;
    P.ops.clear();
    ++P.imageRev;
    if (!open) return;
    VisualOp bg;
    bg.kind = 0; bg.x = 0; bg.y = 0; bg.w = w; bg.h = h;
    bg.color = 0x141826; bg.opacity = 246;
    P.ops.push_back(bg);
    // 标题固定贴顶（y=8），正文从 `首行 y` 开始 —— 两个值分开给，行数与
    // 命中矩形才对得上：存档槽面板 44/88/132 三行刚好占满 176 高。
    double y = std::atof(gUiPanelTop.c_str());
    if (!gUiPanelTitle.empty()) {
        VisualOp t;
        t.kind = 1; t.x = 28; t.y = 8; t.size = 30;
        t.color = 0xFFD8A8; t.opacity = 255; t.text = gUiPanelTitle;
        P.ops.push_back(t);
    }
    for (std::size_t i = 0; i < gUiPanelLines.size(); ++i) {
        if (P.ops.size() >= 60) break;
        const std::string &ln = gUiPanelLines[i];
        if (ln.empty()) { y += rowH; continue; }
        VisualOp t;
        t.kind = 1; t.x = 28; t.y = y; t.size = 28;
        t.color = 0xFFFFFF; t.opacity = 255; t.text = ln;
        P.ops.push_back(t);
        y += rowH;
    }
}

static void GbRenderDialogue(const std::string &who, const std::string &text) {
    if (text.empty() && who.empty()) return;
    // 底板：和 drawText 路径共用同一个 gBackdropGid（剧情里建过就复用）。
    if (gBackdropGid >= 0 && gVisual.layers.find(gBackdropGid) == gVisual.layers.end())
        gBackdropGid = -1;
    if (gBackdropGid < 0) {
        VisualLayer bd;
        bd.id = gVisual.nextId++;
        bd.parent = -1;
        bd.left = 0;
        bd.top = gVisual.height - 200;
        bd.width = gVisual.width;
        bd.height = 200;
        bd.opacity = 178;
        bd.seq = gVisual.seq++;
        VisualOp fill;
        fill.kind = 0;
        fill.x = 0; fill.y = 0;
        fill.w = bd.width; fill.h = bd.height;
        fill.color = 0x0A0A12;
        fill.opacity = 178;
        bd.ops.push_back(fill);
        gBackdropGid = bd.id;
        gVisual.layers[bd.id] = bd;
        ++gWindowFills;
    }
    // M261：已有底板也要**校正几何**。真 KAGEX 建的底版层几何是 (0,0,0,0)
    /// 或屏幕外的坐标，只复用 id 会让「文字看得见、底板不见」—— 画面上
    // 就是白底黑字贴在天上。这里统一拉回 (0, height-200, width, 200)。
    {
        VisualLayer &bd2 = gVisual.layers[gBackdropGid];
        bd2.left = 0;
        bd2.top = gVisual.height - 200;
        bd2.width = gVisual.width;
        bd2.height = 200;
        bd2.visible = true;
        if (bd2.opacity < 120) bd2.opacity = 178;
        bool hasFill = false;
        for (const auto &o : bd2.ops)
            if (o.kind == 0) { hasFill = true; break; }
        if (!hasFill) {
            bd2.ops.clear();
            VisualOp fill2;
            fill2.kind = 0;
            fill2.x = 0; fill2.y = 0;
            fill2.w = bd2.width; fill2.h = bd2.height;
            fill2.color = 0x0A0A12;
            fill2.opacity = 178;
            bd2.ops.push_back(fill2);
            ++bd2.imageRev;
        }
    }
    // M266：「菜单」按钮由宿主直接画。
    //
    // TJS 侧 `__menuButton()` 把层建好了、几何也对（1832,1024 72×40），
    // 但 `GalBoxVisual.setLayer/drawText` 那一路对这个层始终没生效 ——
    // 快照里它是「不可见、不透明度 0、ops 空」，玩家在正文里没有任何
    // 菜单入口（存/读档、历史、设置全进不去）。点击判定本身是好的：
    // `_tapAt()` 里有 `_menuBtnReady==1` 的矩形分支，坐标也来自同两个
    // 常量。所以只补「画」这一半：宿主在正文帧里直接落一个深色小块 +
    // 「菜单」二字，位置与点击矩形完全重合。
    {
        if (gMenuBtnGid < 0 || gVisual.layers.find(gMenuBtnGid) == gVisual.layers.end()) {
            VisualLayer mb;
            mb.id = gVisual.nextId++;
            mb.parent = -1;
            mb.seq = gVisual.seq++;
            gVisual.layers[mb.id] = mb;
            gMenuBtnGid = mb.id;
        }
        VisualLayer &mb = gVisual.layers[gMenuBtnGid];
        mb.left = gVisual.width - 72 - 16;
        mb.top = gVisual.height - 40 - 16;
        mb.width = 72;
        mb.height = 40;
        mb.visible = true;
        mb.opacity = 235;
        mb.ops.clear();
        VisualOp bgm;
        bgm.kind = 0;
        bgm.x = 0; bgm.y = 0; bgm.w = 72; bgm.h = 40;
        bgm.color = 0x1A1E2E; bgm.opacity = 210;
        mb.ops.push_back(bgm);
        VisualOp tx;
        tx.kind = 1;
        tx.x = 10; tx.y = 7; tx.size = 24;
        tx.color = 0xFFFFFF; tx.opacity = 255;
        tx.text = "\u83dc\u5355";
        mb.ops.push_back(tx);
        ++mb.imageRev;
    }
    // 文字层：没有就现建一个，挂在底板之上。
    // M261：**只在几何合理时才复用游戏侧的层**。真 KAGEX 的消息层坐标来自
    // `[meswinopt]`/Config（我们目前是 no-op），实测落到 (1832,1024)，
    // 文字整段画在屏幕外 —— 帧 JSON 里 `text=2` 但画面上一个字都没有。
    // 几何越界就另建一个我们自己的消息层（0, height-200）。
    int gid = -1;
    if (gLastTextGid >= 0 && gVisual.layers.find(gLastTextGid) != gVisual.layers.end() &&
        gLastTextGid != gBackdropGid) {
        const VisualLayer &cand = gVisual.layers[gLastTextGid];
        const bool geomOk =
            cand.left >= -8.0 && cand.left <= gVisual.width - 200.0 &&
            cand.top >= -8.0 && cand.top <= gVisual.height - 60.0;
        if (geomOk) gid = gLastTextGid;
    }
    if (gid < 0) {
        VisualLayer L;
        L.id = gVisual.nextId++;
        L.parent = -1;
        L.left = 0;
        L.top = gVisual.height - 200;
        L.width = gVisual.width;
        L.height = 200;
        L.opacity = 255;
        L.visible = true;
        L.seq = gVisual.seq++;
        gVisual.layers[L.id] = L;
        gid = L.id;
    }
    VisualLayer &L = gVisual.layers[gid];
    L.left = 0;
    L.top = gVisual.height - 200;
    L.ops.clear();
    ++L.imageRev;
    L.visible = true;
    if (L.opacity <= 0) L.opacity = 255;
    L.width = gVisual.width;
    L.height = 200;

    const double size = 30;
    const double margin = 48;
    const double lineH = 42;
    double y = 16;
    if (!who.empty()) {
        VisualOp n;
        n.kind = 1; n.x = margin; n.y = 8; n.size = 22;
        n.color = 0x9AD0FF; n.opacity = 255;
        n.text = who;
        L.ops.push_back(n);
        y = 40;
    }
    // M261：`.scn` 的台词本身带「…」，说话人再从 `将臣「…」` 里剥一次，
    // 屏幕上就成了「「…」」。显示前去掉**最外一层**引号（只一层，台词的
    // 内部引用不动），说话人仍然是加粗小字。
    std::string disp = text;
    if (disp.size() >= 6 && disp.compare(0, 3, "\xe3\x80\x8c") == 0 &&
        disp.compare(disp.size() - 3, 3, "\xe3\x80\x8d") == 0)
        disp = disp.substr(3, disp.size() - 6);
    std::vector<std::string> lines;
    GbWrapJp(disp, size, gVisual.width - margin * 2, lines);
    for (std::size_t i = 0; i < lines.size() && i < 4; ++i) {
        if (lines[i].empty()) { y += lineH; continue; }
        VisualOp t;
        t.kind = 1;
        t.x = margin;
        t.y = y + (double)i * lineH;
        t.size = size;
        t.color = 0xFFFFFF;
        t.opacity = 255;
        t.text = lines[i];
        L.ops.push_back(t);
    }
    if (std::getenv("GALBOX_TRACE_TEXT")) {
        std::fprintf(stderr, "[dlg] layer=%d who=<%s> text=<%s>\n", gid, who.c_str(),
                     text.size() > 60 ? (text.substr(0, 60) + "…").c_str() : text.c_str());
    }
    gLastTextGid = gid;
    ++gTextOps;
    ++gTextFrames;
    gLastTextCache = who.empty() ? disp : (who + "「" + disp + "」");
    // M129f：单独留一份「最后一句真对白」。title 之类的 UI 文字也会写
    // gLastTextCache，混在一起就分不清「剧本到底出没出字」。
    gLastDialogLine = gLastTextCache;
    ++gDialogLines;
}

// M55：最近一次真正落到消息层上的**文字内容**。
// textOps 只是「画了几次字」，证明不了画的是剧本里那句话 —— 打印一行
// 空串也能让 textOps=1。判「能跑别人的包」必须看到原文。
// 返回值同样是新分配的，调用方 Free（理由见 LastTap）。
// 从某一层的绘制流里拼出「当前这一句」（打字机是一字一 op）。
static std::string GbRebuildLayerText(int gid) {
    std::string s;
    auto it = gVisual.layers.find(gid);
    if (it == gVisual.layers.end()) return s;
    // 拼接整层：KAG 的打字机是**一个字一次 drawText**，只取最后一条会得到
    // "に" 这种半句。整层按绘制顺序连起来才是屏幕上那句话。
    //
    // 但整层里存着**前面几句**的 op（KAG 的换句清屏是「全幅透明 fillRect」，
    // 见 MessageLayer.tjs 的 initLineLayer，宿主的 ops 是累积流）。所以从尾部
    // 倒着扫，碰到透明清屏 op 就停 —— 那之后才是当前这一句。
    std::vector<std::string> parts;
    for (auto it2 = it->second.ops.rbegin(); it2 != it->second.ops.rend(); ++it2) {
        const VisualOp &op = *it2;
        if (op.kind == 0 && op.color == 0) break;   // 清屏分隔
        if (op.kind == 1 && !op.text.empty()) parts.push_back(op.text);
    }
    for (auto it2 = parts.rbegin(); it2 != parts.rend(); ++it2) s += *it2;
    return s;
}

extern "C" const char *GalBoxTJS2LastText(void) {
    std::string s = GbRebuildLayerText(gLastTextGid);
    // 清屏之后场景图里已经没有字了，回落到清屏前留下的那份。
    if (s.empty() && !gLastTextCache.empty()) s = gLastTextCache;
    return DupString(s);
}

// M195：在**保活引擎**上跑一段脚本（自验/诊断用）。
// GalBoxTJS2ExecScript 每次都新建引擎，跑完就丢 —— 拿它探真包状态只会
// 得到「Member "kag" does not exist」。要看游戏自己跑到哪了，必须在
// 同一个上下文里执行。返回 {"ok":bool,"error":"..."}。
extern "C" char *GalBoxTJS2EvalRetained(const char *script) {
    if (!gRetainedEngine)
        return DupString("{\"ok\":false,\"error\":\"no retained engine\"}");
    std::wstring w = Utf8ToWide(script ? script : "");
    try {
        gRetainedEngine->ExecScript(w.c_str(), NULL, NULL, TJS_W("galbox-eval"), 0);
    } catch (...) {
        std::string msg, blk;
        long long line = -1;
        try {
            throw;
        } catch (const TJS::eTJSScriptException &e) {
            msg = WideToUtf8(e.GetMessage().c_str());
            if (e.GetBlockName()) blk = WideToUtf8(e.GetBlockName());
            line = static_cast<long long>(e.GetSourceLine());
        } catch (const TJS::eTJS &e) {
            msg = WideToUtf8(e.GetMessage().c_str());
        } catch (...) { msg = "unknown exception"; }
        std::string out = "{\"ok\":false,\"error\":\"" + JsonEscape(msg)
            + "\",\"block\":\"" + JsonEscape(blk)
            + "\",\"line\":" + std::to_string(line) + "}";
        return DupString(out.c_str());
    }
    return DupString("{\"ok\":true}");
}

// M23：带坐标的一次点击。先让 TJS 判「落在哪个按钮上」，再走同一条推进路径
// —— 触点语义只在 TJS 里定义一次（矩形常量与画按钮时用的同一组）。
extern "C" int GalBoxTJS2TapAt(double x, double y) {
    if (!gRetainedEngine) return 0;
    std::ostringstream os;
    os << "global.__galboxClickPulse = 1;"
       << " global.__galboxClickModal = 0;"
       << " try { if(kag.mainConductor._menuOpen == 1 || kag.mainConductor._slotOpen == 1"
       << " || kag.mainConductor._histOpen == 1 || kag.mainConductor._setOpen == 1"
       << " || kag.mainConductor._chapOpen == 1) global.__galboxClickModal = 1; } catch(epm) {}"
       << " try { kag.mainConductor._tapChoice = \"\";"
       << " kag.mainConductor._tapAt(" << x << "," << y << "); }"
       << " catch(eta) { kag.mainConductor._titleBtnErr = \"\" + eta.message; }";
    std::string body = os.str();
    std::wstring w = Utf8ToWide(body.c_str());
    try {
        gRetainedEngine->ExecScript(w.c_str(), NULL, NULL, TJS_W("m23-tapat"), 0);
    } catch (...) {
        CaptureCurrentException();
        return 0;
    }
    char *t = GalBoxTJS2AdvanceTap();
    if (t) { gLastTapText = t; GalBoxTJS2Free(t); }
    return 1;
}

// M38：自动模式的一拍。真机上由 App 每帧（或每 0.5 秒）调一次 ——
// 「玩家不点，剧情也往前走」这件事不能靠 ExecScript 收尾的 idle pump:
// 那条路只在「刚跑完一个脚本」时走一次，不是时钟。
// 返回 1 表示这一拍真的推进了一句。
// M41：宿主游标之后第一句「没读过」的对白所在节点（-1 = 都读过）。
// 判据用它比对快进停下的位置；走 TapAt 同一条引擎，不重开上下文。
extern "C" long long GalBoxTJS2NextUnreadNode(void) {
    if (!gRetainedEngine) return -1;
    tTJSVariant r;
    try {
        gRetainedEngine->EvalExpression(TJS_W("GalBoxVisual.nextUnreadNode()"), &r, NULL,
                                        TJS_W("m41-next-unread"), 0);
    } catch (...) {
        CaptureCurrentException();
        return -1;
    }
    return (long long)(tjs_int64)r;
}

// M46：判据用它模拟「关掉 App 再进来」。
extern "C" const char *GalBoxTJS2VisitedPack(void) {
    static std::string s;
    s = ScnVisitedPack();
    return s.c_str();
}

extern "C" long long GalBoxTJS2ReloadScn(void) {
    if (!gRetainedEngine) return -1;
    tTJSVariant r;
    try {
        gRetainedEngine->EvalExpression(TJS_W("GalBoxVisual.reloadScn()"), &r, NULL,
                                        TJS_W("m46-reload"), 0);
    } catch (...) {
        CaptureCurrentException();
        return -1;
    }
    return (long long)(tjs_int64)r;
}

extern "C" int GalBoxTJS2AutoTick(void) {
    if (!gRetainedEngine) return 0;
    // 自动拍 = 一次「虚拟点击」：先竖一个 pulse 让点击 snippet 知道这次不是
    // 玩家点的，再走完全相同的 snippet。这样 kag 上下文和点击路径一模一样，
    // 不用另开一段脚本（另开的脚本里拿不到 kag —— 实测验过）。
    try {
        const std::wstring on = TJS_W("global.__galboxAutoPulse = 1;");
        gRetainedEngine->ExecScript(on.c_str(), NULL, NULL, TJS_W("m38-pulse"), 0);
    } catch (...) {
        CaptureCurrentException();
        return 0;
    }
    char *r = GalBoxTJS2AdvanceTap();
    if (r) GalBoxTJS2Free(r);
    return 1;
}

// M195：时间泵。真机由 CADisplayLink 每帧驱动；离线自验没有帧循环，
// 必须显式把「导体运行 + 定时器 + 动作/转场」推若干拍，否则游戏停在
// `[wt]` / `[wait]` 这类等时间的标签上永远不动（自验实测 scenemode.ks:27）。
extern "C" int GalBoxTJS2Pump(int beats) {
    if (!gRetainedEngine) return 0;
    if (beats <= 0) beats = 1;
    if (beats > 200000) beats = 200000;
    std::string src =
        "var __n = 0;\n"
        "if((typeof global.kag) != \"undefined\") {\n"
        " var __max = " + std::to_string(beats) + ";\n"
        " while(__n < __max) {\n"
        "  var __moved = 0;\n"
        "  try { if(kag.conductor.status == kag.conductor.mRun) { kag.conductor.timerCallback(); __moved = 1; } } catch(e) {}\n"
        "  try { if(kag.timerCallback !== void) { kag.timerCallback(); __moved = 1; } } catch(e) {}\n"
        "  try { if(kag.actionTimerCallback !== void) { kag.actionTimerCallback(); __moved = 1; } } catch(e) {}\n"
        "  __n++;\n"
        "  if(__moved == 0) break;\n"
        " }\n"
        "}\n"
        "global.__galboxPumped = __n;\n";
    try {
        std::wstring w = Utf8ToWide(src.c_str());
        gRetainedEngine->ExecScript(w.c_str(), NULL, NULL, TJS_W("m195-pump"), 0);
    } catch (...) { CaptureCurrentException(); return 0; }
    try {
        tTJSVariant v;
        gRetainedEngine->EvalExpression(TJS_W("global.__galboxPumped"), &v, NULL,
                                        TJS_W("m195-pump-r"), 0);
        return (int)(tjs_int)v;
    } catch (...) { return 0; }
}

extern "C" char *GalBoxTJS2AdvanceTap(void) {
    if (!gRetainedEngine) {
        static const char *kNone = "{\"ok\":false,\"reason\":\"no retained engine\"}";
        return DupString(kNone);
    }
    std::string tap;
    std::string tapErr, tapBlk;
    long long tapLine = -1;
    try {
        static const char *kTapSnippet =
            "global.__galbox_tap = \"\";\n"
            "if((typeof global.kag) != \"undefined\") {\n"
            // M14：剧情分段 —— 点一下就把下一句喂进去（fer 之前 conductor 已经
            // 停在上一句的结尾）。
            // M20：标题页的「开始游戏」按钮 —— 真机第一屏唯一的入口。
            // M26：选项菜单 —— _tapAt 把「点了第几个」写进 _tapChoice（"sel<i>"），
            // 这里真选一次：宿主拨游标 + 立刻喂下一段。必须在标题按钮分支
            // 之前，否则 _tapChoice 会被它清掉。
            // M38：这一拍是「自动」还是「玩家点的」—— 由 GalBoxTJS2AutoTick 事先竖的
            // global pulse 决定。读完立刻清掉，免得下一帧被误当自动。
            " var apulse = 0;\n"
            " try { if(global.__galboxAutoPulse == 1) apulse = 1;"
            " global.__galboxAutoPulse = 0; } catch(eap) {}\n"
            // M292：这一拍是不是「玩家真的点了一下」。TapAt 在调 _tapAt 之前
            // 竖 __galboxClickPulse=1；dumper 每帧都会调 AdvanceTap 当帧钟，
            // 那条路没有 pulse。以前不区分，于是「每帧 = 一次点击」，
            // 不点也每帧喂一段 —— 剧情自己播完（附录 G 的 P1）。
            " var clicked = 0;\n"
            " try { if(global.__galboxClickPulse == 1) clicked = 1;"
            " global.__galboxClickPulse = 0; } catch(ecp) {}\n"
            // M292：点之前面板是不是开着。关面板的那一下不能顺手翻页 ——
            // 关完再读 _menuOpen 已经是 0，所以必须用 pre-tap 快照。
            " var preModal = 0;\n"
            " try { if(global.__galboxClickModal == 1) preModal = 1;"
            " global.__galboxClickModal = 0; } catch(ecm0) {}\n"
            " var menupicked = 0;\n"
            " try {"
            "  var _tm = kag.mainConductor._tapChoice;"
            "  if(typeof _tm == \"String\" && _tm != \"\" && _tm.length > 3"
            "     && (_tm.substring(0, 3) == \"mnu\" || _tm.substring(0, 4) == \"hist\""
            "         || _tm.substring(0, 4) == \"slot\" || _tm.substring(0, 3) == \"set\""
            "         || _tm.substring(0, 5) == \"fgsyn\""
            "         || _tm.substring(0, 4) == \"chap\")) {"
            "   kag.mainConductor._tapChoice = \"\";"
            "   kag.mainConductor._menuTap(_tm);"
            "   menupicked = 1;"
            "  }"
            " } catch(emn) { global.__galbox_tap = \"mnu:\" + emn.message; }\n"
            " var selpicked = 0;\n"
            " try {"
            "  var _tc2 = kag.mainConductor._tapChoice;"
            // ⚠️ 空串在 TJS2 里是空指针字符串，对它取 .length 直接 SIGSEGV
            //（M25 在 title.ks 上撞过一次）。必须先 != "" 再谈长度。
            "  if(typeof _tc2 == \"String\" && _tc2 != \"\" && _tc2.length > 3"
            "     && _tc2.substring(0, 3) == \"sel\") {"
            "   kag.mainConductor._tapChoice = \"\";"
            "   kag.mainConductor._selectPick(+( _tc2.substring(3, _tc2.length - 3) ));"
            "   selpicked = 1;"
            "  }"
            " } catch(esl) { global.__galbox_tap = \"sel:\" + esl.message; }\n"
            " try {"
            "  if(kag.mainConductor._titleBtnReady == 1"
            "     && kag.mainConductor._titleBtnPressed == 0) {"
            // M23：按哪个按钮由 _tapAt(x,y) 事先写进 _tapChoice；没坐标的
            // 老接口（真机点屏任意处）默认「开始游戏」。
            "   var _tc = kag.mainConductor._tapChoice;"
            "   kag.mainConductor._tapChoice = \"\";"
            "   if(_tc == \"continue\") kag.mainConductor._titleContinue();"
            "   else kag.mainConductor._titleBegin();"
            "  }"
            " } catch(etb) {}\n"
            " var segfed = 0;"
            " try {"
            // M36：任何面板打开时剧情必须冻结。原来这一段「只要段没到底就续喂」，
            // 结果玩家一翻历史，游标就被偷偷往前推一句（历史总行数跟着涨）。
            "  var _frozen = preModal;"
            "  try { if(kag.mainConductor._histOpen == 1) _frozen = 1;"
            "    if(kag.mainConductor._slotOpen == 1) _frozen = 1;"
            // M282：菜单和设置漏在这条闸门外 —— 实测开着菜单/设置时每点一下
            // 背景剧情都往下走一句（玩家在调字号，剧情自己在播）。
            "    if(kag.mainConductor._menuOpen == 1) _frozen = 1;"
            "    if(kag.mainConductor._setOpen == 1) _frozen = 1;"
            "    if(kag.mainConductor._chapOpen == 1) _frozen = 1; } catch(efz) {}"
            "  if(_frozen == 0 && clicked == 1 && apulse == 0 && kag.mainConductor._scnActive == 1"
            "     && kag.mainConductor._scnSegEnd == 0"
            "     && kag.conductor.status != kag.conductor.mRun) {"
            "   var _sn = kag.mainConductor._scnSegPlay();"
            "   if(_sn !== void && _sn > 0) segfed = 1;"
            "  }"
            " } catch(esg0) {}\n"
            // M184：KAG3（不是 KAGEX）的超链接菜单。
            //
            // 官方 KAG3 demo 的入口是 `[start_select] -> [link target=*章节]…
            // [endlink] -> [end_select] -> [s]`。这些 link 是 MessageLayer 里
            // 的**可点区域**：官方 MessageLayer.tjs:40 走
            // `parent.onButtonClick(linkNum)` → `processLink(num)` → 跳目标。
            // 但宿主这一拍只发 `onPrimaryClick()`（无坐标的「任意处点击」），
            // 永远选不中任何链接，于是每次都落到「メニューに戻る」那条，
            // 回退到 *syokai_start 反复重画同一屏 —— 官方 demo 30 句就停死、
            // 335 次点击全在一个循环里烧掉的根因。
            //
            // 闸门用 `_selCount == 0`：KAGEX 的 `[sel]` 由宿主拨游标
            // （_tapChoice="sel<i>" + _selectPick）走自己那条路，_selCount > 0
            // 时这里一律不动，避免把千恋那条已验证的 193 句路径改坏。
            " var linkpicked = 0;\n"
            " try {\n"
            "  var ltOn = 0;\n"
            "  try { if(global.__galboxLinkTap == 1) ltOn = 1; } catch(elo0) {}\n"
            "  if(ltOn == 1 && menupicked == 0 && selpicked == 0 && segfed == 0 && apulse == 0\n"
            "     && kag.mainConductor._selCount == 0\n"
            "     && kag.conductor.status != kag.conductor.mRun\n"
            "     && (typeof kag.messageLayer) != \"undefined\"\n"
            "     && kag.messageLayer.numLinks > 0\n"
            "     && kag.messageLayer.selProcessLock != 1) {\n"
            "   kag.messageLayer.onButtonClick(0);\n"
            "   linkpicked = 1;\n"
            "  }\n"
            " } catch(elk) { global.__galbox_tap = \"link:\" + elk.message; }\n"
            // M275：面板是模态的。菜单/存档槽/历史任一打开时，点在面板上
            // 不该顺手把剧情推一句 —— 实测点「存档」后，背景那句跟着换了。
            " var mnpModal = preModal;\n"
            " try { if(kag.mainConductor._menuOpen == 1) mnpModal = 1;\n"
            "  if(kag.mainConductor._slotOpen == 1) mnpModal = 1;\n"
            "  if(kag.mainConductor._histOpen == 1) mnpModal = 1;\n"
            "  if(kag.mainConductor._setOpen == 1) mnpModal = 1;\n"
            "  if(kag.mainConductor._chapOpen == 1) mnpModal = 1; } catch(eMm0) {}\n"
            " var before = kag.conductor.status;\n"
            " try {\n"
            "  if(menupicked == 1) { /* 菜单动作（存/读档/开关）不该再推进剧情 */ }\n"
            "  else if(selpicked == 1) { /* 选项已经选过并喂了新段，别再推进 */ }\n"
            "  else if(linkpicked == 1) { /* 链接触发了跳转，这一拍不再推进 */ }\n"
            "  else if(segfed == 1) { /* 这一拍已经由分段喂过一句，别再重跑本段 */ }"
            "  else if(apulse == 1) { /* 自动拍：交给下面的自动段，按时间闸门决定 */ }\n"
            "  else if(mnpModal == 1) { /* 面板开着：点击只归面板，不推进剧情 */ }\n"
            "  else if(clicked == 0) { /* M292：不是玩家点击（只是帧钟），绝不推进 */ }\n"
            "  else if(before == kag.conductor.mWait) kag.onPrimaryClick();\n"
            "  else if(before != kag.conductor.mRun) kag.processGo();\n"
            " } catch(e) { global.__galbox_tap = \"advance:\" + e.message; }\n"
            // M264：正文态每拍确保「菜单」按钮在位。`_scnBegin` 里那次调用
            // 实测没成功（`_menuBtnReady` 恒 0，玩家在正文里没有任何菜单入口），
            // 这里补齐并把失败原因带到 diag 里。
            " ; try {\n"
            " if(kag.mainConductor._scnActive == 1 && kag.mainConductor._menuBtnReady != 1) {\n"
            "  var _mb = kag.mainConductor.__menuButton();\n"
            "  if(_mb != 1) global.__galbox_tap += \"|mbFail=\" + kag.mainConductor._menuErr;\n"
            " }\n"
            " } catch(eMb9) { global.__galbox_tap += \"|mbE=\" + eMb9.message; }\n"
            " ; try { global.__galbox_tap += \"|mo=\" + kag.mainConductor._menuOpen + \",\""
            "  + kag.mainConductor._menuErr + \",\" + kag.mainConductor._menuLastAct + \",\""
            "  + kag.mainConductor._tapChoice; } catch(eMo) { global.__galbox_tap += \"|moE=\" + eMo.message; }\n"
            " ; try { global.__galbox_tap += \"|mbV=\" + kag.mainConductor._scnActive + \",\""
            "  + kag.mainConductor._menuBtnReady + \",\" + kag.mainConductor._menuErr + \",\""
            "  + kag.mainConductor._menuBtnX + \",\" + kag.mainConductor._menuBtnY; } catch(eMbV) { global.__galbox_tap += \"|mbVE=\" + eMbV.message; }\n"
            " ; try { global.__galbox_tap += \"|sg=\" + kag.mainConductor._scnSegCalls"
            "  + \"/\" + kag.mainConductor._scnSegEnd + \":\" + kag.mainConductor._scnSegErr; }"
            " catch(esg9) { global.__galbox_tap += \"|sgE=\" + esg9.message; }\n"
            // M35：快进。菜单把 _fastOn 打开后，这一拍不再是「8 拍走一句」，
            // 而是「一直喂段、一直跑拍，直到段尾 / 选项 / 剧本结束」。这正是
            // 玩家按住 Ctrl 时的语义，也是 45 188 句对白唯一能忍的读法。
            " var fast = (kag.mainConductor._fastOn == 1) ? 1 : 0;\n"
            " var rounds = 0;\n"
            " while(rounds < (fast == 1 ? 1600 : 1)) {\n"
            // M41：分段那边撞到未读剧情会把 _fastOn 清回 0。这里的 fast 是
            // 循环外算的常量，不重读就会「玩家已看见停下、剧情还在自己跑」。
            "  if(fast == 1 && kag.mainConductor._fastOn != 1) break;\n"
            "  var b = 0;\n"
            "  while(b < (fast == 1 ? 2000 : 8) && kag.conductor.status != 0) {\n"
            "   try { kag.conductor.timerCallback(); }\n"
            "   catch(e2) { global.__galbox_tap = \"beat:\" + e2.message; break; }\n"
            "   b++;\n"
            "  }\n"
            // M260：**非快进也要喂段**。原来这一段被 `fast == 1` 挡着，
            // 玩家正常点一下的路径里根本没有 `_scnSegPlay()` —— 上一段
            // `kag.process()` 跑完、Conductor 落到 mStop（=0），队列空了，
            // 于是每拍都 `processGo()` 空转：进正文后 40 帧 seg 恒 1、
            // 永远是白屏。快进只是多喂几轮，喂段本身是每拍必须做的事。
            "  var segFed2 = 0;\n"
            // M283：这一条才是「面板开着剧情还在走」的真凶 —— 它每拍无条件
            // 喂段，上面那套 _frozen 只挡了另一条路径。面板（菜单/槽/历史/
            // 设置）任一打开就整拍不动，玩家的点击只归面板。
            "  var _frozen2 = preModal;\n"
            "  try { if(kag.mainConductor._histOpen == 1) _frozen2 = 1;"
            "   if(kag.mainConductor._slotOpen == 1) _frozen2 = 1;"
            "   if(kag.mainConductor._menuOpen == 1) _frozen2 = 1;"
            "   if(kag.mainConductor._setOpen == 1) _frozen2 = 1;"
            "   if(kag.mainConductor._chapOpen == 1) _frozen2 = 1; } catch(efz2) {}\n"
            "  if(_frozen2 == 0 && (clicked == 1 || fast == 1) && kag.mainConductor._scnActive == 1\n"
            "     && kag.mainConductor._scnSegEnd == 0) {\n"
            "   var _sn2 = 0;\n"
            "   try { _sn2 = kag.mainConductor._scnSegPlay(); } catch(esg2) {}\n"
            "   if(_sn2 !== void && _sn2 > 0) segFed2 = 1;\n"
            "  }\n"
            "  if(fast == 1 && segFed2 == 1) { rounds++; continue; }\n"
            "  rounds++;\n"
            "  if(fast == 0) break;\n"
            " }\n"
            // M38：自动模式。apulse 只在 GalBoxTJS2AutoTick 里竖起来，所以这一段
            // 「玩家点一下」永远不会走到；反过来自动拍也绝不冒充玩家点击。
            " if(apulse == 1) {"
            "  try {"
            "   var an = GalBoxVisual.nowMs();"
            "   var alast = kag.mainConductor._autoLastMs;"
            "   var agap = kag.mainConductor._autoGap;"
            "   var ablocked = 0;"
            "   if(kag.mainConductor._histOpen == 1) ablocked = 1;"
            "   if(kag.mainConductor._slotOpen == 1) ablocked = 1;"
            "   if(kag.mainConductor._menuOpen == 1) ablocked = 1;"
            "   if(kag.mainConductor._setOpen == 1) ablocked = 1;"
            "   if(kag.mainConductor._selActive == 1) ablocked = 1;"
            "   kag.mainConductor._autoDbg = \"\" + ablocked + \"/\" + (an - alast);"
            "   if(ablocked == 0 && an > 0 && (alast == 0 || (an - alast) >= agap)"
            "      && kag.conductor.status != kag.conductor.mRun) {"
            "    kag.mainConductor._autoLastMs = an;"
            "    kag.mainConductor._autoTicks = kag.mainConductor._autoTicks + 1;"
            "    if(kag.conductor.status == kag.conductor.mWait) {"
            "     kag.onPrimaryClick();"
            "     if(kag.conductor.status != kag.conductor.mRun) kag.conductor.run();"
            "    } else kag.processGo();"
            "    if(kag.mainConductor._scnActive == 1"
            "       && kag.mainConductor._scnSegEnd == 0"
            "       && kag.conductor.status != kag.conductor.mRun) {"
            "     try { kag.mainConductor._scnSegPlay(); } catch(eas) {}"
            "    }"
            "   }"
            "  } catch(eau) { kag.mainConductor._autoDbg = \"err:\" + eau.message; }"
            " }"
            " var st = \"\";\n"
            " try { st = kag.mainConductor.curStorage; } catch(e3) { st = \"?\"; }\n"
            // M195：这一大段状态串读的全是**骨架**成员（__tagCount /
            // _titleBtnReady / transCount ...）。真运行用的是游戏自己的
            // KAGEX，这些成员根本不存在 —— 不裹 try 的话，整拍点击会在
            // 「拼诊断字符串」这一步抛出去，玩家看到的就是「点了没反应」。
            " var tcK = -8, tcF = -8;\n"
            " try { tcK = kag.transCount; } catch(eTK) {}\n"
            " try { if(kag.fore !== void && kag.fore.transCount !== void) tcF = kag.fore.transCount; } catch(eTF) {}\n"
            " try {\n"
            " global.__galbox_tap = (global.__galbox_tap == \"\" ? \"ok\" : global.__galbox_tap)\n"
            "  + \"|\" + before + \"->\" + kag.conductor.status\n"
            "  + \"|tags=\" + kag.mainConductor.__tagCount\n"
            "  + \"|st=\" + st"
            // M184：最后派发的标签名。跑包「点不动」时，dt 里的 dt 是累计次数，
            // 看不出停在哪；lastTagName 是 Conductor.onTag 每次前置的，直接可读。
            "  + \"|lt=\" + (kag.mainConductor.lastTagName === void"
            "           ? \"?\" : kag.mainConductor.lastTagName)"
            // M260：`kag.transCount` 属于骨架成员，真 KAGEX 的 MainWindow 里
            // 没有这个 var，读它就是 `Member "transCount" does not exist`。
            // 这一句原来裸露在拼串里，一抛就把整次点击（以及随后的标签处理）
            // 带崩 —— 进正文后每帧重试同一个 tag、永久白屏的正是这里。
            "  + \"|tc=\" + tcK"
            "  + \",\" + tcF"
            "  + \"|cs=\" + kag.conductor.status\n"
            // M129 诊断：标题按钮按下去之后到底发生了什么。真包在标题页停住
            // 时，第一件要分清的是「没按下」「按下但 start.ks 没跑起来」。
            "  + \"|tb=\" + kag.mainConductor._titleBtnReady"
            "  + \",\" + kag.mainConductor._titleBtnPressed"
            "  + \",\" + kag.mainConductor._titleBtnErr"
            "  + \",\" + kag.mainConductor._scnActive"
            "  + \",\" + kag.mainConductor._scnSegErr"
            // M129d：`[next]` 到底有没有进我们的 handler（0=没进，链路根本不在我们手上）
            "  + \",\" + kag.mainConductor._nxtCalls"
            "  + \",\" + kag.mainConductor._nxtOk"
            "  + \",\" + kag.mainConductor._nxtErrs"
            "  + \",\" + kag.mainConductor._nxtErrMsg"
            "  + \",\" + kag.mainConductor._nxtResolved"
            "  + \",\" + kag.mainConductor._nxtTried"
            "  + \",\" + kag.mainConductor._dbgTagCount"
            "  + \",\" + kag.mainConductor._dbgTag"
            "  + \",\" + kag.mainConductor._dbgTagLine"
            // M129d：跳转/解析位置全景（停在 jump 之后就必须看这几项）
            "  + \"|jp=\" + kag.mainConductor.__jumpCalls"
            "  + \",\" + kag.mainConductor.__jumpErrs"
            "  + \",\" + kag.mainConductor.__jumpErrMsg"
            "  + \",\" + kag.mainConductor.__jumpTotal"
            "  + \",\" + kag.mainConductor.__loopGuarded"
            "  + \"|cs=\" + kag.mainConductor.curStorage"
            "  + \",\" + kag.mainConductor.curLine"
            "  + \",\" + kag.mainConductor.__tagCount"
            "  + \"|sp=\" + kag.mainConductor._scnPlayCalls"
            "  + \",\" + kag.mainConductor._scnPlayOk"
            "  + \",\" + kag.mainConductor._scnPlayErr"
            "  + \",\" + kag.mainConductor._scnPlayStorage"
            "  + \"|ss=\" + kag.mainConductor.__sysjumpCalls"
            "  + \",\" + kag.mainConductor.__sysjumpTo"
            "  + \",\" + kag.mainConductor.__sysjumpErrs"
            "  + \",\" + kag.mainConductor.__sysjumpErrMsg"
            "  + \"|st8=\" + kag.mainConductor.__setCalls"
            "  + \",\" + kag.mainConductor.__setDel"
            "  + \",\" + kag.mainConductor.__setEval"
            "  + \",\" + kag.mainConductor.__setErr"
            "  + \",\" + kag.mainConductor.__setTfStart"
            "  + \",\" + kag.mainConductor._nxtStorage"
            "  + \"|sb=\" + kag.mainConductor._scnBeginLog"
            "  + \"|nl=\" + kag.mainConductor._nxtLog"
            "  + \"|dt=\" + kag.mainConductor._dbgTrace;\n"
            " } catch(eStat) { global.__galbox_tap = \"ok|stat:\" + eStat.message; }\n"
            "; try { global.__galbox_tap += \"|mc=\" + kag.mainConductor.__macPreloadCount; }"
            " catch(emc) { global.__galbox_tap += \"|mc=?\"; }\n"
            // M129f：正文链 —— chc = 解析器发出的 ch（逐字）标签数，
            // chv = 最后一个字，hch = MainWindow handlers 里 ch 的实体类型。
            "; try { global.__galbox_tap += \"|chc=\" + kag.mainConductor.__chCount + \",\" + kag.mainConductor.__chLast; }"
            " catch(ech1) { global.__galbox_tap += \"|chc=E\" + ech1.message; }\n"
            // KAGEX 里没有 kag.handlers（那是 KAG3 的名字），派发走
            // kag.mainConductor.handlers —— 探错对象只会恒打印 hc=E，
            // 看起来像「ch handler 丢了」，其实是探针探错了地方。
            "; try { global.__galbox_tap += \",hc=\" + (typeof kag.mainConductor.handlers[\"ch\"]); }"
            " catch(ech2) { global.__galbox_tap += \",hc=E\" + ech2.message; }\n"
            "; try { global.__galbox_tap += \",cm=\" + (typeof kag.currentMessages) + \",mw=\" + (typeof kag.mainWindow); }"
            " catch(ech3) { global.__galbox_tap += \",cm=E\" + ech3.message; }\n"
            // ⚠️ 这里必须**重新起一条语句**（`+=`）。历史事故：本段前面最后一个
            // 语句已经被 `;` 收尾（ech3 的 catch），而这里却接着写 `+ "," + ...`，
            // 于是整段成为「算完就丢的孤儿表达式」—— `ex / seg / sel / menu /
            // hist / imgs / slot / set / rs / hj / qs` 十几个诊断字段从来没进过
            // payload。2026-12-08 REALSELECT 就是被它坑的：选项其实已经跳到 *a
            // 并续播了一段，但 `|sel=` 字段根本不在 JSON 里，测试判「点了没反应」。
            " ; try { global.__galbox_tap += \",\" + kag.mainConductor.__scnTimeCalls"
            "  + \"|ex=\" + kag.mainConductor.__tagTrace"
            "  + \"|seg=\" + kag.mainConductor._scnSegCalls"
            "  + \"/\" + kag.mainConductor._scnSegEnd"
            "  + \":\" + kag.mainConductor._scnSegErr"
            // M26：选项诊断（菜单数, 选项数, 已选次数, 上次目标, 跳转返回值）
            "  + \"|sel=\" + kag.mainConductor.__selectMenus"
            "  + \",\" + kag.mainConductor._selCount"
            "  + \",\" + kag.mainConductor._selPicks"
            "  + \",\" + kag.mainConductor._selLastPick"
            "  + \",\" + kag.mainConductor._selChooseRet"
            "  + \",\" + kag.mainConductor.__selectCalls"
            "  + \",\" + kag.mainConductor.__selectErrs"
            "  + \",\" + kag.mainConductor._selErr"
            // M27：游戏内菜单（开/按钮/存档数/读档数/存档光标/读档光标/错误）
            "  + \"|menu=\" + kag.mainConductor._menuOpen"
            "  + \",\" + kag.mainConductor._menuBtnReady"
            "  + \",\" + kag.mainConductor._menuSaves"
            "  + \",\" + kag.mainConductor._menuLoads"
            "  + \",\" + kag.mainConductor._menuSaveCursor"
            "  + \",\" + kag.mainConductor._menuLoadCursor"
            "  + \",\" + kag.mainConductor._menuErr"
            // M35：快进开关（第 7 段；前 6 段的按位取值不受影响）
            "  + \",\" + kag.mainConductor._fastOn"
            // M38：自动开关（第 8 段）
            "  + \",\" + kag.mainConductor._autoOn"
            "  + \",\" + kag.mainConductor._autoTicks"
            "  + \",\" + kag.mainConductor._autoDbg"
            // M30：回想（打开/显示行数/总行数/第一行片段）
            "  + \"|hist=\" + kag.mainConductor._histOpen"
            "  + \",\" + kag.mainConductor._histShown"
            "  + \",\" + kag.mainConductor._histLines"
            "  + \",\" + kag.mainConductor._histFirst"
            "  + \",\" + kag.mainConductor._histDump"
            // M126 诊断：解析层累计产出过多少个 image/img 标签
            "  + \"|imgs=\" + kag.mainConductor.__imgSeen"
            "  + \",\" + kag.mainConductor.__liCalls"
            "  + \",\" + kag.mainConductor.__liSkipSt"
            "  + \",\" + kag.mainConductor.__liSkipGid"
            "  + \",\" + kag.mainConductor.__imgFails"
            "  + \",\" + kag.mainConductor.__imgErrTxt"
            "  + \",\" + kag.mainConductor.__imgThrow"
            // M31：槽位选择（面板开/模式/最近槽/已存在掩码）
            "  + \"|slot=\" + kag.mainConductor._slotOpen"
            "  + \",\" + kag.mainConductor._slotMode"
            "  + \",\" + kag.mainConductor._menuSlot"
            "  + \",\" + kag.mainConductor._slotMarks"
            "  + \",\" + kag.mainConductor._menuErr"
            // M37：三槽时间戳（; 拼）与「有摘要」位掩码
            "  + \",\" + kag.mainConductor._slotStamps"
            "  + \",\" + kag.mainConductor._slotLineMask"
            // M39：设置（面板开/间隔档/字号）
            "  + \"|set=\" + kag.mainConductor._setOpen"
            "  + \",\" + kag.mainConductor._setGapIdx"
            "  + \",\" + kag.mainConductor._fontSize"
            "  + \",\" + kag.mainConductor._autoGap"
            // M40：快速存读档（次数/次数/光标）
            "  + \"|rs=\" + kag.mainConductor._restoreBgAppl"
            "  + \",\" + kag.mainConductor._restoreBgStorage"
            "  + \",\" + kag.mainConductor._restoreBgmAppl"
            "  + \",\" + kag.mainConductor._restoreBgmStorage"
            "  + \",\" + kag.mainConductor._restoreFgAppl"
            "  + \",\" + kag.mainConductor._restoreFgStorage"
            "  + \"|hj=\" + kag.mainConductor._histJumps"
            "  + \",\" + kag.mainConductor._histJumpNode"
            "  + \"|qs=\" + kag.mainConductor._quickSaves"
            "  + \",\" + kag.mainConductor._quickLoads"
            "  + \",\" + kag.mainConductor._quickCursor; }"
            " catch(eDiag) { global.__galbox_tap += \"|diag:\" + eDiag.message; }\n"
            // M42：当前真正画在屏幕上的背景（读档判据要拿它比对）
            " try { global.__galbox_tap += \"|bgs=\" + kag.mainConductor._lastBgShown; }"
            " catch(ebgs) { global.__galbox_tap += \"|bgs=?\"; }\n"
            " try { global.__galbox_tap += \"|bgms=\" + kag.mainConductor._lastBgmShown; }"
            " catch(ebgm) { global.__galbox_tap += \"|bgms=?\"; }\n"
            " try { global.__galbox_tap += \"|fgs=\" + kag.mainConductor._lastFgShown; }"
            " catch(efgs) { global.__galbox_tap += \"|fgs=?\"; }\n"
            // M47：三层各站着谁（空=没人）。多人同屏的判据就看这里有两个不同值。
            " try {\n"
            "  var _fk = kag.mainConductor._fgKeys;\n"
            "  if(_fk === void) global.__galbox_tap += \"|fgl=\";\n"
            "  else global.__galbox_tap += \"|fgl=\" + _fk[0] + \";\" + _fk[1] + \";\" + _fk[2]\n"
            "   + \",slot=\" + kag.mainConductor._fgSlotUsed;\n"
            " } catch(efgl) { global.__galbox_tap += \"|fgl=?\"; }\n"
            // M48：存档里记的三层立绘（「读档整屏回来」的判据看这里）
            " try {\n"
            "  global.__galbox_tap += \"|fgsv=\" + GalBoxVisual.slotFgShown(0)\n"
            "   + \";\" + GalBoxVisual.slotFgShown(1) + \";\" + GalBoxVisual.slotFgShown(2);\n"
            " } catch(efsv) { global.__galbox_tap += \"|fgsv=?\"; }\n"
            // M49：章节回览（开,章节数,跳转次数,最后跳的章节）
            " try {\n"
            "  global.__galbox_tap += \"|chap=\" + kag.mainConductor._chapOpen\n"
            "   + \",\" + kag.mainConductor._chapCount\n"
            "   + \",\" + kag.mainConductor._chapActs\n"
            "   + \",\" + kag.mainConductor._chapLast\n"
            "   + \",\" + kag.mainConductor._chapNode\n"
            "   + \";cur=\" + kag.mainConductor._chapCur\n"
            "   + \";\" + kag.mainConductor._chapDbg;\n"
            " } catch(echp) { global.__galbox_tap += \"|chap=?\"; }\n"
            " // M4r：排版诊断 —— 消息层在 kag.fore.messages[i]（MainWindow.tjs:2887）\n"
            " try {\n"
            "  var _ml = kag.fore.messages[0];\n"
            "  global.__galbox_tap += \"|iw=\" + _ml.imageWidth\n"
            "   + \",rx=\" + _ml.relinexpos\n"
            "   + \",fs=\" + _ml.fontSize\n"
            "   + \",fh=\" + _ml.lineLayer.font.height\n"
            "   + \",ar=\" + _ml.autoReturn\n"
            "   + \",jc=\" + kag.mainConductor.__jumpCalls\n"
            "   + \",lg=\" + kag.mainConductor.__loopGuarded\n"
            "   + \",mw=\" + _ml.width + \",mh=\" + _ml.height;\n"
            " } catch(e4) { global.__galbox_tap += \"|diag:\" + e4.message; }\n"
            "}\n";
        const unsigned int textBefore = gTextOps;
        std::wstring w = Utf8ToWide(kTapSnippet);
        gRetainedEngine->ExecScript(w.c_str(), NULL, NULL, TJS_W("m3m-tap"), 0);
        tTJSVariant r;
        gRetainedEngine->EvalExpression(TJS_W("global.__galbox_tap"), &r, NULL,
                                        TJS_W("m3m-tap-read"), 0);
        ttstr s(r);
        tap = WideToUtf8(s.c_str());
        // M4o：这一拍里有新字写进某个层 ⇒ 那就是消息层，必须点亮。
        // 官方 MessageLayer 的 show() 依赖 setVisible/opacity 这条链，而骨架
        // 的消息层默认是隐藏的 —— 字画了却看不见（REALPLAY 的 textVisibleOps=0）。
        if (gTextOps > textBefore && gLastTextGid >= 0) {
            auto it = gVisual.layers.find(gLastTextGid);
            if (it != gVisual.layers.end()) {
                it->second.visible = true;
                it->second.opacity = 255;
            }
        }
    } catch (...) {
        CaptureCurrentException();
        tap = "tap threw";
        // 自验：把这一拍真正抛出来的正文带回去，否则「tap threw」四个字
        // 什么都说明不了（M195）。
        try {
            throw;
        } catch (const TJS::eTJSScriptException &e) {
            tapErr = WideToUtf8(e.GetMessage().c_str());
            if (e.GetBlockName()) tapBlk = WideToUtf8(e.GetBlockName());
            tapLine = static_cast<long long>(e.GetSourceLine());
        } catch (const TJS::eTJSScriptError &e) {
            tapErr = WideToUtf8(e.GetMessage().c_str());
            if (e.GetBlockName()) tapBlk = WideToUtf8(e.GetBlockName());
            tapLine = static_cast<long long>(e.GetSourceLine());
        } catch (const TJS::eTJS &e) {
            tapErr = WideToUtf8(e.GetMessage().c_str());
        } catch (...) {
            tapErr = "unknown C++ exception";
        }
    }
    gLastTapText = tap;
    std::string out = "{\"ok\":true,\"tap\":\"";
    out += JsonEscape(tap.c_str());
    out += "\"";
    if (!tapErr.empty()) {
        out += ",\"tapError\":\"" + JsonEscape(tapErr) + "\"";
        out += ",\"tapBlock\":\"" + JsonEscape(tapBlk) + "\"";
        out += ",\"tapLine\":" + std::to_string(tapLine);
    }
    // M4r：单帧排版上限跟着每拍返回 —— 一整句可能在**一次 tap 内**打完又清掉，
    // 事后取快照只能看到残帧，这里读的是当场累计的峰值。
    out += "\",\"frameTextOps\":" + std::to_string(gMaxFrameTextOps);
    out += ",\"frameTextRows\":" + std::to_string(gMaxFrameTextRows);
    out += ",\"textOps\":" + std::to_string(gTextOps);
    out += "}";
    return DupString(out.c_str());
}

// ---- M51：把引擎报错翻成人话 -------------------------------------------
// 启动器最常见的失败不是「跑不动」，而是「跑不动但不知道为什么」。玩家导
// 入一个包，看到 `Member "MenuItem" does not exist` 只会卸载。这里把它归
// 成有限的几类，每类给一句中文结论 + 一句下一步该干嘛。
//
// 输入只取 error（必给）与 where/fatalBlock（可空，脚本位置）。输出是给
// UI 直接显示的 JSON，不含内部实现细节 —— 玩家看得懂，我们也能据此统计
// 「哪个包卡在哪一类」。
extern "C" char *GalBoxTJS2Diagnose(const char *error, const char *where) {
    const std::string err = error ? error : "";
    const std::string loc = where ? where : "";
    std::string code = "ok";
    std::string friendly = "没有错误";
    std::string hint;

    auto Has = [](const std::string &s, const char *k) {
        return s.find(k) != std::string::npos;
    };

    if (err.empty()) {
        // 保持 ok
    } else if (Has(err, "Member \"") && Has(err, "does not exist")) {
        // 只认第一种写法：Member "X" does not exist
        std::string name;
        const std::string key = "Member \"";
        const std::size_t p = err.find(key);
        if (p != std::string::npos) {
            const std::size_t b = p + key.size();
            const std::size_t q = err.find('"', b);
            if (q != std::string::npos) name = err.substr(b, q - b);
        }
        code = "missing-native-class";
        friendly = name.empty()
                       ? "这个游戏用到了我们还没实现的吉里吉里内部功能"
                       : "这个游戏用到了我们还没实现的功能：" + name;
        hint = loc.empty() ? "可以换个包先玩；我们按出现频次补。"
                           : ("出问题的脚本：" + loc);
    } else if (Has(err, "cannot open entry script")) {
        code = "no-entry";
        friendly = "包里找不到启动脚本";
        hint = "正常的吉里吉里包根目录应该有 startup.tjs，请确认导入的是完整的游戏本体。";
    } else if (Has(err, "script not found") || Has(err, "cannot find") ||
               Has(err, "storage not found") || Has(err, "not found")) {
        code = "missing-script";
        friendly = "包里缺一个脚本文件";
        hint = loc.empty() ? "包可能不完整，或只导出了一部分资源。"
                           : ("缺的是：" + loc);
    } else if (Has(err, "construction threw @") || Has(err, "tTJS construction threw")) {
        code = "engine-init";
        friendly = "引擎没起来（初始化阶段就失败了）";
        hint = "换一个包对照一下：如果所有包都这样，是播放器的问题；只有这个包，是包的问题。";
    } else if (Has(err, "syntax error") || Has(err, "Syntax error") ||
               Has(err, "parse error")) {
        code = "script-syntax";
        friendly = "脚本语法解析失败";
        hint = "这个包可能被改坏了，或者用的不是标准吉里吉里脚本。";
    } else if (Has(err, "cannot open") || Has(err, "cannot read")) {
        code = "missing-resource";
        friendly = "包里缺一个资源文件";
        hint = loc.empty() ? "资源可能被删减过。" : ("缺的是：" + loc);
    } else if (Has(err, "Runtime error") && Has(err, "Null")) {
        code = "null-reference";
        friendly = "脚本用到了空对象";
        hint = "多见于这个包依赖的系统脚本没跑起来。";
    } else {
        code = "unknown";
        friendly = "这个包没能跑起来";
        hint = "把这句话下面那行原文反馈给我们，可以加快定位。";
    }

    std::string out = "{\"ok\":true,\"code\":\"";
    out += JsonEscape(code.c_str());
    out += "\",\"friendly\":\"";
    out += JsonEscape(friendly.c_str());
    out += "\",\"hint\":\"";
    out += JsonEscape(hint.c_str());
    out += "\",\"where\":\"";
    out += JsonEscape(loc.c_str());
    out += "\",\"raw\":\"";
    out += JsonEscape(err.c_str());
    out += "\"}";
    return DupString(out.c_str());
}
