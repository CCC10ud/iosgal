// TJS2Runtime.hpp — M0：可复用的 TJS2 虚拟机实例封装
//
// 为什么要这一层：
//   到目前为止 engine 侧每次需要跑 TJS2 都现场 `new tTJS()`、跑完立刻 Release
//   （HostBridge.cpp 的 SmokeTest / ExecScript 都是这个形态）。诊断够用，但当
//   M1 要把 Window / Layer / Sound 这些宿主对象长期挂在 VM 上时，就必须有一个
//   **存活期明确、可重复启停、能注入资源解析器** 的实例。
//
// 这一层只做四件事，不做渲染、不碰 KAG：
//   1) 生命周期：start() / stop()，同一进程内可反复启停（换游戏包就重建）；
//   2) 资源注入：脚本文件从 StorageReader 读（XP3 / 目录 / 内存夹具都行），
//      VM 不直接碰文件系统；
//   3) 错误边界：任何脚本异常都收敛成 Error{message, block, line, trace}，
//      stub 不抛出到调用方，进程不崩；
//   4) GC 根：C++ 侧长期持有的 TJS 对象必须登记（否则被标记清除回收，
//      这是 TJS2 桥接最常见的随机闪退来源）；另有 pump() 供 M1 接事件循环。
//
// 编译约束：本文件与官方 TJS2 头同源，必须用 build_tjs2_*.sh 的那套 flags
// （-DTJS2_POSIX / -include tjs2_compat.h / stub/malloc.h）。不要放进普通
// app target 直接编译。
#ifndef GALBOX_TJS2_RUNTIME_HPP
#define GALBOX_TJS2_RUNTIME_HPP

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace galbox {
namespace tjs {

struct Error {
    bool set = false;
    std::string message;        // 人类可读的一句话
    std::string block;          // 出错脚本名（execText 的 name）
    int line = 0;               // 1-based，0 表示未知
    std::string trace;          // TJS2 自带 trace（可能为空）

    void clear() { set = false; message.clear(); block.clear(); line = 0; trace.clear(); }
};

// 脚本正文解析：path 是脚本名（如 "system/Utils.tjs"），成功时 out 为 UTF-8 正文。
using StorageReader = std::function<bool(const std::string& path, std::string& out)>;

class Runtime {
public:
    Runtime() = default;
    ~Runtime();
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // 创建 VM。reader 可为空（此时 execFile 一律失败）。
    bool start(StorageReader reader, std::string* err);
    void stop();
    bool running() const;

    // 执行一段脚本正文。name 只用于错误定位（block 名）。
    bool execText(const std::string& text, const std::string& name,
                  std::string* result, std::string* err);

    // 通过注入的 reader 读脚本再执行；reader 缺失或读不到时失败。
    bool execFile(const std::string& path, std::string* result, std::string* err);

    // 表达式求值，结果序列化成字符串（数字/字符串/布尔/void 各按其表示）。
    bool eval(const std::string& expression, std::string* out, std::string* err);

    // 编译成字节码（不执行），用于 M0 的「编译→加载」闭环。
    bool compile(const std::string& text, const std::string& name, bool expression,
                 std::vector<uint8_t>* out, std::string* err);

    // 加载并执行字节码。
    bool execBytecode(const std::vector<uint8_t>& bytecode, const std::string& name,
                      std::string* result, std::string* err);

    // GC 根：登记一个求值结果，使其在 VM GC 后仍可取出。
    bool retainRoot(const std::string& key, const std::string& expression,
                    std::string* err);
    bool rootValue(const std::string& key, std::string* out) const;
    void releaseRoot(const std::string& key);
    size_t rootCount() const;
    // 手动触发一次标记清除（测试与长加载后都用得上）。
    void collectGarbage();

    // 事件循环桩：M1 接 CADisplayLink 时每个 tick 调一次；hook 可观察 tick。
    void setPumpHook(std::function<void(int)> hook);
    int pump();
    int pumpCount() const;

    const Error& lastError() const { return error_; }
    std::string version() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    Error error_;
};

}  // namespace tjs
}  // namespace galbox

#endif  // GALBOX_TJS2_RUNTIME_HPP
