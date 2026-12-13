// HostInterface.hpp — GalBox ↔ 官方 TJS2 宿主契约（Milestone 1，已对齐上游源码）
//
// 【重要更正】本文件早期版本是离线凭印象写的 iTJS2Host / iTVPHost / iTVPFileSystem
// 抽象接口。核对 vendored 官方源码后确认：TJS2 **核心**里根本没有 iTJS2Host，
// 也没有 tp_stub 的 TVP* 平台层。TJS2 核心真正的宿主边界只有：
//
//   1) tjs.h:192-199 的 4 个全局函数指针（默认实现返回 NULL）：
//        TJSCreateTextStreamForRead(const ttstr&, const ttstr&) -> iTJSTextReadStream*
//        TJSCreateTextStreamForWrite(...)                        -> iTJSTextWriteStream*
//        TJSCreateBinaryStreamForRead(...)                      -> tTJSBinaryStream*
//        TJSCreateBinaryStreamForWrite(...)                     -> tTJSBinaryStream*
//      调用点：tjsArray.cpp:269/375/422/434、tjsDictionary.cpp:76/88
//      （Array.load/save、Dictionary.load/save、二进制字节码）。
//   2) tjsConfig.cpp:30 的 TJSGetTickCount()（Windows 分支 GetTickCount；
//      POSIX 分支已在 M0 编译通过，无需宿主实现）。
//
// tp_stub / TVP* 平台接口属于 kirikiri2 的插件层（KAG、视觉、音频、事件），
// 是 Milestone 2 的工作，不是 TJS2 核心的前置条件。
//
// 本契约暴露 GalBox 侧的宿主实现入口：把上述 4 个函数指针安装到
// XP3Archive（游戏包内文件）+ Documents（散文件/存档）上。
// 实现见 HostStreams.cpp。

#ifndef GALBOX_HOST_INTERFACE_HPP
#define GALBOX_HOST_INTERFACE_HPP

#include <string>
#include <vector>

namespace galbox {
class XP3Archive;

namespace host {

// 安装宿主：archive 为当前打开的游戏包（可为 nullptr，表示只有散文件）；
// storageRoot = Documents（可写，存档落点）；bundleRoot = app bundle（只读资源）。
// 调用后 TJS::TJSCreate* 四个函数指针全部指向 GalBox 实现。
//
// archive 故意是非 const 指针：XP3Archive::read() 会移动内部 std::ifstream
// 游标，不是 const 方法（宿主逻辑上只读，不修改归档内容）。
void Install(XP3Archive* archive,
             const std::string& storageRoot,
             const std::string& bundleRoot);

// M50：兼容模式开关。开启后 `system/` 与 `system_polyfill/` 一律从 bundleRoot
// 读，游戏自带的那份不参与 —— 启动器用统一运行时跑别人的剧本。
void SetIgnoreGameSystem(bool v);
bool IgnoreGameSystem();

// M53：per-game 隔离。设置后存档 / 已读 / 设置落到 storageRoot/games/<key>/，
// 游戏之间互不可见；骨架（system/）不隔离，所有游戏共用。空串 = 关闭。
// key 只保留 [A-Za-z0-9_-]，其余字符丢弃（包名里什么字符都有）。
void SetGameKey(const std::string& key);
std::string GameKey();

// 恢复官方默认实现（返回 NULL），用于卸载游戏包或单元测试收尾。
void Uninstall();

bool IsInstalled();

// 自测/诊断：记录 TJS2 实际向宿主请求了多少次文件（证明宿主线确实被走到）。
unsigned int ReadCallCount();
unsigned int WriteCallCount();

// ---- Milestone 2b：Storages 自动路径（官方 StorageIntf 的最小实现） ----
// 官方 Initialize.tjs 开头连调 13 次 Storages.addAutoPath("system/") 等，
// 之后所有 Scripts.execStorage / Storages.isExistentStorage 都只传短文件名
// （例："Utils.tjs"），必须由 autoPath 展开成 "system/Utils.tjs"。
// 官方注释明确写「後に指定した物が、より優先されて使用される」：后加的优先，
// 所以解析时逆序遍历。Install()/Uninstall() 会清空该列表。
void ClearAutoPaths();
void AddAutoPath(const std::string& path);
unsigned int AutoPathCount();
unsigned int AutoPathHitCount();
std::string LastResolvedPath();
bool IsExistentStorage(const std::string& name);

// M76：真包常用裸文件名要脚本（KAGLoadScript("exroll.tjs")，文件在
// sysscn/ 下），骨架 Initialize 没那份 addAutoPath 表，所以补了一道
// 「全包唯一同名」兜底。但这会让"错误 autoPath 必须失败"这类判据失效
// （M2b 用例），因此给测试/宿主一个显式开关，默认开（真包是主要目标）。
void SetUniqueBasenameFallback(bool on);
// M82：system/ 脚本改成「游戏包优先，骨架兜底」。
// 我们是 vendor 的旧版 KAG 骨架，游戏可能带着更新的系统脚本
// （真包 MainWindow.tjs 有 733 个类成员，我们的骨架只有 238 个函数），
// 骨架优先会让游戏调到自己版本里才有的成员时直接 member-not-found。
void SetGameSystemFirst(bool on);
// M85：对应 Storages.removeAutoPath。
void RemoveAutoPath(const std::string& path);
std::string GetPlacedPath(const std::string& name);

// M5：当前安装的归档（可能为 nullptr）。SCN 里的资源是**游戏图鉴名**
// （"画面_黒"），要用 XP3Archive::resolveResource 才映射到真实文件路径。
XP3Archive* InstalledArchive();

// M4y：把一段 UTF-8 文本落成可写 storage（剧情 .scn 翻成 .ks 后交给 KAG 执行）。
// 走的是和官方 Storages 同一套写入路径，因此 KAG 的 process() 能照常读到。
bool WriteTextStorage(const std::string& name, const std::string& utf8);
// M295：与 WriteTextStorage 同源的删除（用于清「章节已读」标记）。
bool RemoveStorage(const std::string& name);

// ---- Milestone 2b：文本解码诊断 ----
// 官方 KAG3 与商业游戏的 system/*.tjs 是 Shift-JIS（无 BOM）。
// 「脚本没抛异常」不足以证明解码正确：逐字节 latin-1 兜底也能让注释/字符串
// 语法过关。因此暴露实际采用的编码与 Shift-JIS 命中次数作为硬判据。
// 取值："none" / "empty" / "utf-8-bom" / "utf-16le" / "utf-8" /
//       "cp932" / "shift_jis" / "latin1-fallback"（静态字符串，勿 free）。
// M26：与 Storages 同一套解码（BOM/UTF-8/CP932 判定）的文本入口，
// 供宿主侧预解析剧本（TJS 侧拿不到 [select] 的无名属性）。
std::wstring DecodeText(const std::vector<uint8_t>& d);

const char* LastTextEncoding();
unsigned int ShiftJisReadCount();

// ---- Milestone 2d：游戏根目录（官方 System.exePath 的语义） ----
// 官方 Initialize.tjs 里 `System.exePath + "video/"`、「二重起動チェック」的
// createAppLock 键值，都建立在「exePath 是游戏根目录（带尾部分隔符）」上。
// 返回安装时传入的 storageRoot（不带尾部斜杠）；未安装返回空串。
std::string StorageRootPath();

// Milestone 2 待办（不在本契约内，先记边界）：
//   - KAG 插件的 TP_STUB 平台层：TVPGetTickCount / TVPPrint /
//     TVPThrowExceptionMessage / TVPPostEvent / TVPProcessEvents / TVPGetAppPath
//   - 事件队列 → iOS run loop + CADisplayLink（KAG @wait 靠它推进）
//   - KAG → 渲染/音频/输入回调面（文本、图像、层、转场、选项）
//   - TLG/TPP/WAV/OGG 解码、视频换 AVFoundation

}  // namespace host
}  // namespace galbox

#endif  // GALBOX_HOST_INTERFACE_HPP
