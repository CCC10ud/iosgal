// tjs2_runtime_test.cpp — M0 自测：可复用 TJS2 虚拟机封装
//
// 判据不是"编译过了"，而是六件事各自有可观测结果：
//   1) 启停可重复：stop 后重新 start，同一个对象还能跑（换包就是这样重建）
//   2) 资源可注入：脚本正文从 StorageReader 来，VM 不碰文件系统
//   3) 错误有边界：脚本 throw 收敛成 block/line/trace，且 VM 仍可用
//   4) 字节码闭环：compile → execBytecode 结果一致（M5 缓存脚本的前提）
//   5) GC 根有效：清掉全局变量 + 强制 GC 后，登记 root 的值仍拿得到
//   6) 事件循环桩：pump 计数与 hook 真的被驱动（M1 接定时器的挂点）
//
#include "TJS2Runtime.hpp"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

using galbox::tjs::Runtime;

static int gPass = 0;
static int gFail = 0;

static void check(bool cond, const std::string& name) {
    if (cond) {
        ++gPass;
        std::printf("PASS %s\n", name.c_str());
    } else {
        ++gFail;
        std::printf("FAIL %s\n", name.c_str());
    }
}

int main() {
    setbuf(stdout, nullptr);
    std::map<std::string, std::string> files;
    files["system/Utils.tjs"] = "function double(x){ return x * 2; }\n";
    auto reader = [&files](const std::string& path, std::string& out) {
        auto it = files.find(path);
        if (it == files.end()) return false;
        out = it->second;
        return true;
    };

    Runtime rt;
    std::string err;
    std::string out;

    // 1) 启停 + 求值
    check(rt.start(reader, &err), "start：VM 起来（" + err + "）");
    check(rt.running(), "start 后 running() 为真");
    check(rt.eval("1+2*3", &out, &err) && out == "7", "eval 1+2*3 == 7（实际 '" + out + "'）");
    check(!rt.version().empty(), "版本号可读（" + rt.version() + "）");

    // 2) 脚本从注入的 reader 读，能力真的生效（不是只读文件计数）
    check(rt.execFile("system/Utils.tjs", &out, &err), "execFile 读到注入脚本（" + err + "）");
    check(rt.eval("double(21)", &out, &err) && out == "42",
          "注入脚本里定义的 double(21) == 42（实际 '" + out + "'）");
    check(!rt.execFile("system/Missing.tjs", &out, &err), "缺失脚本按失败返回，不静默当空脚本");
    check(rt.lastError().block == "system/Missing.tjs",
          "缺失脚本的错误里带路径（" + rt.lastError().block + "）");

    // 3) 异常收敛：跑到第 3 行 throw，报 block/line，且 VM 不崩、还能继续跑
    const std::string bad = "var a = 1;\nvar b = 2;\nthrow new Exception(\"boom\");\n";
    check(!rt.execText(bad, "bad.tjs", &out, &err), "抛异常时 execText 返回 false");
    check(rt.lastError().set, "错误结构被置位");
    check(rt.lastError().block == "bad.tjs", "错误 block 是脚本名（" + rt.lastError().block + "）");
    check(rt.lastError().line == 3, "错误行号是 3（实际 " + std::to_string(rt.lastError().line) + "）");
    check(rt.lastError().message.find("boom") != std::string::npos,
          "错误信息含脚本原话（" + rt.lastError().message + "）");
    check(rt.eval("1+1", &out, &err) && out == "2", "异常之后 VM 仍可求值");

    // 4) 字节码闭环：表达式编译后再加载，结果一致
    std::vector<uint8_t> code;
    check(rt.compile("return 6*7;", "expr.tjs", true, &code, &err),
          "compile 产出字节码（" + std::to_string(code.size()) + " bytes）");
    check(code.size() > 8, "字节码非空（不是编译器空转）");
    check(rt.execBytecode(code, "expr.tjs", &out, &err) && out == "42",
          "execBytecode 回放到 42（实际 '" + out + "'）");

    // 5) GC 根：全局变量清空后，root 仍持有字符串值
    check(rt.execText("var secret = \"keepme\";", "root.tjs", nullptr, &err), "建全局字符串");
    check(rt.retainRoot("s", "secret", &err), "登记 GC root");
    check(rt.rootCount() == 1, "root 计数 1");
    check(rt.execText("secret = void;", "root.tjs", nullptr, &err), "清掉全局引用");
    rt.collectGarbage();
    check(rt.rootValue("s", &out) && out == "keepme",
          "GC 后 root 仍拿到 keepme（实际 '" + out + "'）");
    rt.releaseRoot("s");
    check(rt.rootCount() == 0, "释放后 root 计数归零");
    rt.collectGarbage();
    check(rt.running(), "释放 root 后再 GC 不崩");

    // 6) 事件循环桩
    int ticks = 0;
    rt.setPumpHook([&ticks](int t) { ticks = t; });
    check(rt.pump() == 1 && rt.pump() == 2 && rt.pump() == 3, "pump 递增计数");
    check(ticks == 3 && rt.pumpCount() == 3, "pump hook 收到 tick=3");

    // 1') 反复启停：同一对象 stop 再 start，仍然可用（无全局状态泄漏）
    rt.stop();
    check(!rt.running(), "stop 后 running() 为假");
    check(rt.start(reader, &err) && rt.running(), "第二次 start 成功");
    check(rt.eval("2+2", &out, &err) && out == "4", "重建后 eval 2+2 == 4");
    rt.stop();
    check(rt.start(reader, &err), "第三次 start 成功");
    check(rt.eval("\"a\"+\"b\"", &out, &err) && out == "ab", "重建后字符串拼接正常");
    rt.stop();

    std::printf("M0 运行时封装: %d PASS / %d FAIL\n", gPass, gFail);
    if (gFail == 0) std::printf("M0_RESULT=OK\n");
    return gFail == 0 ? 0 : 1;
}
