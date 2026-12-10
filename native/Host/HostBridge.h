// HostBridge.h — Milestone 1c：app 侧调用官方 TJS2 的纯 C 边界
//
// 为什么不直接在 GBEngineBridge.mm 里 include "tjs.h"：
//   官方 TJS2 头依赖一整套构建开关（-DTJS2_POSIX / -include tjs2_compat.h /
//   stub/malloc.h；M2d 起不再定义 TJS_NO_REGEXP），而 app target 是 ObjC++ + ARC。
//   两边编译选项一旦不一致，tjs_char / 类布局就会错位。
//   因此把「碰官方头」的代码全部关在 HostBridge.cpp 里，它由
//   build_tjs2_*.sh 用与核心库完全相同的一套 flags 编译；app 只见纯 C 函数。
//
// 二进制边界：app 链接 libtjs2_ios.a + HostStreams_ios.o + HostBridge_ios.o；
// XP3Archive.o 由 app target 自己编译，绝不重复打包。
//
// archive 用 void* 传递：它就是 GBEngineBridge.mm 里那个
// static galbox::XP3Archive 的地址，HostBridge.cpp 内 reinterpret_cast 回来。

#ifndef GALBOX_HOST_BRIDGE_H
#define GALBOX_HOST_BRIDGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* 打开游戏包后安装宿主：把 4 个流工厂指到 XP3Archive + Documents + bundle。
   返回 1 表示宿主已安装；archive 为 NULL 时返回 0。 */
int  GalBoxTJS2Install(void *archive, const char *storageRoot,
                       const char *bundleRoot);

/* 卸载游戏包时恢复官方默认流工厂（返回 NULL）。 */
void GalBoxTJS2Uninstall(void);

/* 真跑一次 TJS2：构造引擎 → eval → Array.load(probeFile) 回调宿主读 →
   Array.save 回调宿主写。返回 UTF-8 JSON 字符串（malloc），由调用方 Free。
   probeFile 可传 NULL 或 ""，此时跳过读回调检查。 */
char *GalBoxTJS2SmokeTest(const char *probeFile);

/* Milestone 2a: execute a .tjs entry script from the game package.
   The official startup.tjs calls Scripts.execStorage(...), which is registered
   as a TJS2 native static class by this layer and loads further .tjs files
   through the GalBox host stream. probeExpression (optional, UTF-8 TJS2 code)
   is evaluated afterwards to prove functions from the loaded script work.
   Returns UTF-8 JSON (malloc), caller frees via GalBoxTJS2Free. */
char *GalBoxTJS2ExecScript(const char *entryName, const char *probeExpression);

/* Milestone 2c: tell TJS2 the real screen size (System.screenWidth /
   desktopWidth). Optional; defaults to 1280x720 until the UI layer calls it. */
void GalBoxTJS2SetScreenSize(int width, int height);

/* M2e-32 负向对照专用：在 ExecScript 之前关掉 Scripts.evalStorage 的注册，
   让引擎在官方 MainWindow.tjs 调用它时真抛 Member does not exist。默认开启；
   app 侧不要调用。传 0 关闭、非 0 开启。 */
void GalBoxTJS2SetEvalStorageEnabled(int enabled);

/* M2e-47 负向对照专用：关掉宿主空闲泵（-5 后回し标签的 idle 重发），
   复现「标签永远挂起」的历史行为。默认开启；app 侧不要调用。 */
void GalBoxTJS2SetIdlePumpEnabled(int enabled);

/* M1（⑧ 第 1 步）：Window / Layer 的可视化场景图，JSON（malloc，调用方 Free）。
   每个图层带 id/parent/几何/透明度/可见性，以及 fillRect / drawText 指令队列；
   平台侧按 seq 叠放。脚本未创建任何图层时返回 window 段与空 layers。 */
char *GalBoxTJS2VisualSnapshot(void);

/* 清空场景图（换游戏包或重新开始一局时调用）。 */
void GalBoxTJS2VisualClear(void);

/* M1b：跑一段内置演示脚本（直接调 GalBoxVisual，不依赖 KAG 脚本），
   返回同一形状的快照 JSON；宿主未安装/引擎未启动时返回 NULL。
   用途：让 iOS 侧渲染层在没有可玩步骤之前也能被真数据驱动。 */
char *GalBoxTJS2RunVisualDemo(void);

void GalBoxTJS2Free(char *p);

/* 供 UI 判断本包是否真的链接了 TJS2（无库时降级出包会返回 0）。 */
int  GalBoxTJS2Available(void);

/* ---- M50 / M51 / M53 / M55 / M57 ----------------------------------------
   这一组是「启动器」形态才需要的能力，之前只在本文件对应的 .cpp 里定义，
   没有出口声明 —— ObjC++ 侧要用就只能靠局部 extern，漏一个就编不过。
   macOS runner 恢复后第一次真编 iOS 时就是这么炸的（9 个 undeclared
   identifier）。统一在这里声明，别再散落到各调用方。 */

/* M50：兼容模式 —— 游戏的 system/ 与 startup.tjs 是否让开、改用内置骨架。 */
void GalBoxTJS2SetIgnoreGameSystem(int v);
int  GalBoxTJS2IgnoreGameSystem(void);

/* M194：真运行 —— 包内 system/ 与内置骨架同名时谁优先。
   true  = 游戏的 system/*.tjs 优先（真运行；缺文件才用骨架兜底）
   false = 骨架优先（启动器兼容口径）。 */
void GalBoxTJS2SetGameSystemFirst(int v);

/* M194c：带坐标的一次点击（舞台坐标）。返回 1 = 已把点击喂进引擎。 */
int  GalBoxTJS2TapAt(double x, double y);

/* M195：在保活引擎上执行一段脚本（自验/诊断）。返回 JSON（malloc）。 */
char *GalBoxTJS2EvalRetained(const char *script);

/* M53：per-game 隔离的目录 key（存档/已读/设置各自独立）。 */
void GalBoxTJS2SetGameKey(const char *key);
const char *GalBoxTJS2GameKey(void);

/* M55/M57：保活引擎（不保活就无法连续点击推进）、推进一拍、自动模式一拍。
   AdvanceTap 返回 UTF-8 JSON（malloc，调用方 Free）。 */
void GalBoxTJS2SetRetainEngine(int on);
char *GalBoxTJS2AdvanceTap(void);
int  GalBoxTJS2AutoTick(void);
/* M195：离线自验用的时间泵，推进导体/定时器若干拍。 */
int  GalBoxTJS2Pump(int beats);

/* M51：把裸错误正文翻成人话（8 类）。返回 UTF-8 JSON（malloc）。 */
char *GalBoxTJS2Diagnose(const char *error, const char *where);

#ifdef __cplusplus
}
#endif

#endif  /* GALBOX_HOST_BRIDGE_H */
