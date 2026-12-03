// test_m1_visual.cpp — Milestone 1（⑧ 第 1 步）自测：Window / Layer 数据面
//
// 这一轮不接 UIKit 渲染（M1b），只证明「脚本里的窗口与图层被宿主收成了
// 一张结构化场景图」。判据全部落在 GalBoxTJS2VisualSnapshot() 的 JSON 上，
// 而不是「函数被调用过」这种自证式计数。
//
// 验证 7 件事：
//   1) 未安装宿主时快照返回空场景（不崩、不假装有图层）；
//   2) Window() 构造把窗口根登记成宿主屏幕尺寸 1280x720；
//   3) 每个 Layer 一个稳定 id，父层关系与脚本一致（根层 parent=-1）；
//   4) setPos/setSize 的几何真的同步进快照；
//   5) visible=false 的层在快照里是 false（而不是被丢掉）；
//   6) colorRect / drawText 变成绘制指令，带正文与颜色；
//   7) 显式 finalize 后图层从快照移除（id 不复用、其余层不受影响）。
//
// 成功打印 M1V_RESULT=OK；build_tjs2_test.sh 检查该标记。
#include "HostBridge.h"
#include "XP3Archive.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static int Fail(const char *why, const char *json) {
    std::printf("[m1v] FAIL: %s\n[m1v] json=%s\n", why, json ? json : "(null)");
    std::printf("M1V_RESULT=ERR\n");
    return 3;
}

static bool Has(const char *json, const char *needle) {
    return json && std::strstr(json, needle) != NULL;
}

// 数 JSON 里出现几次 needle（判据里要区分「有一个」和「有两个」）。
static int Count(const char *json, const char *needle) {
    if (!json) return 0;
    int n = 0;
    const char *p = json;
    const size_t len = std::strlen(needle);
    while ((p = std::strstr(p, needle)) != NULL) { ++n; p += len; }
    return n;
}

int main(int argc, char **argv) {
    std::setbuf(stdout, NULL); // 崩溃诊断: 不丢已打印进度
    const char *gameDir = (argc > 1) ? argv[1] : "native/TJS2/build/m1v_game";
    const char *storage = (argc > 2) ? argv[2] : ".";

    // ---- 1) 未安装：快照必须是空场景，不能崩 ---------------------------
    char *j0 = GalBoxTJS2VisualSnapshot();
    std::printf("[m1v] uninstalled snapshot -> %s\n", j0 ? j0 : "(null)");
    if (!j0) return Fail("snapshot returned NULL before install", NULL);
    if (Count(j0, "\"id\":") != 0) return Fail("snapshot had layers before install", j0);
    if (Count(j0, "\"layers\":[]") != 1) return Fail("empty snapshot not empty", j0);
    GalBoxTJS2Free(j0);

    galbox::XP3Archive arc;
    std::string err;
    if (!arc.open(gameDir, &err)) {
        std::printf("[m1v] open directory-mode game failed: %s\n", err.c_str());
        return Fail("cannot open game folder", NULL);
    }
    if (!arc.isDirectoryMode()) return Fail("fixture is not a directory-mode archive", NULL);

    if (!GalBoxTJS2Install(&arc, storage, ""))
        return Fail("Install returned 0", NULL);

    // ---- 2) 跑脚本：建窗口 + 三层 + 指令 + 销毁一层 ---------------------
    char *run = GalBoxTJS2ExecScript("startup.tjs", "1");
    std::printf("[m1v] exec -> %s\n", run ? run : "(null)");
    if (!run) return Fail("ExecScript returned NULL", NULL);
    if (!Has(run, "\"ok\":true")) return Fail("startup.tjs failed to run", run);
    GalBoxTJS2Free(run);

    char *j = GalBoxTJS2VisualSnapshot();
    std::printf("[m1v] snapshot -> %s\n", j ? j : "(null)");
    if (!j) return Fail("snapshot returned NULL after exec", NULL);

    // 2) 窗口根 = 宿主屏幕（骨架传 0 ⇒ 用 gScreenWidth/gScreenHeight）
    if (!Has(j, "\"window\":{\"width\":1280.00,\"height\":720.00"))
        return Fail("window root is not the host screen size", j);

    // 3) 三层（base / msg / hide），gone 已 finalize
    if (Count(j, "\"seq\":") != 3) return Fail("expected exactly 3 layers", j);
    // 根层 parent=-1；msg 的父层是 base(id=1)；hide 的父层是 msg(id=2)
    if (Count(j, "\"parent\":-1") != 1) return Fail("root layer parent is not -1", j);
    if (!Has(j, "\"id\":2,\"parent\":1,")) return Fail("msg layer parent is not base(1)", j);
    if (!Has(j, "\"id\":3,\"parent\":2,")) return Fail("hide layer parent is not msg(2)", j);

    // 4) 几何同步
    if (!Has(j, "\"left\":40.00,\"top\":500.00,\"width\":1200.00,\"height\":180.00"))
        return Fail("setPos geometry did not reach the snapshot", j);
    // setSize 在 base 上：整屏
    if (!Has(j, "\"left\":0.00,\"top\":0.00,\"width\":1280.00,\"height\":720.00"))
        return Fail("setSize geometry did not reach the snapshot", j);

    // 5) 隐藏层保留在场景图里，只是 visible=false
    if (Count(j, "\"visible\":false") < 1) return Fail("hidden layer lost its visible flag", j);

    // 6) 绘制指令
    if (!Has(j, "{\"kind\":\"fillRect\",\"x\":0.00,\"y\":0.00,\"w\":1200.00,\"h\":180.00,\"color\":0,"))
        return Fail("colorRect did not become a fillRect op", j);
    // M4q：Layer.drawText 现在把 Font.height 一起透传，快照多出 "size" 字段
    //（数值不锁定 —— 字号来源是官方 MessageLayer，夹具里没有字体配置时走兜底）。
    if (!Has(j, "{\"kind\":\"drawText\",\"x\":10.00,\"y\":20.00,\"size\":"))
        return Fail("drawText did not carry text/color", j);
    if (!Has(j, "\"color\":16777215,\"text\":\"hello GalBox\"}"))
        return Fail("drawText lost its color/text after the font size was added", j);
    if (!Has(j, "\"droppedOps\":0")) return Fail("ops were dropped unexpectedly", j);

    // 7) finalize 移除：gone 层（第 4 个分配）不在快照里
    if (Has(j, "\"id\":4,")) return Fail("finalized layer still in the snapshot", j);

    // 顺序判据：按 seq 叠放，id 单调
    if (!Has(j, "\"layers\":[{\"id\":1,\"parent\":-1"))
        return Fail("layers are not emitted in creation order", j);

    GalBoxTJS2Free(j);

    // 清空后可重建：clear 之后场景空，但 id 继续递增（不复用）
    GalBoxTJS2VisualClear();
    char *j2 = GalBoxTJS2VisualSnapshot();
    if (!Has(j2, "\"layers\":[]")) return Fail("Clear did not empty the scene", j2);
    GalBoxTJS2Free(j2);

    // ---- 8) M1b 演示接口：不依赖 KAG 脚本，直接产出可渲染的三层场景 --------
    char *demo = GalBoxTJS2RunVisualDemo();
    std::printf("[m1v] demo snapshot -> %s\n", demo ? demo : "(null)");
    if (!demo) return Fail("visual demo returned NULL", NULL);
    if (!Has(demo, "\"droppedOps\":0")) return Fail("demo dropped ops", demo);
    if (Count(demo, "\"seq\":") != 3) return Fail("demo should build exactly 3 layers", demo);
    // 图层 id 是**进程内递增**的（本场景前面已经分配过 4 个），判据不能写死 2/3，
    // 只能按几何与父子关系核对：子层 160,120,960,480、页脚 620 处 opacity 200。
    if (!Has(demo, "\"left\":160.00,\"top\":120.00,\"width\":960.00,\"height\":480.00"))
        return Fail("demo box geometry wrong", demo);
    if (!Has(demo, "\"left\":0.00,\"top\":620.00,\"width\":1280.00,\"height\":100.00,\"opacity\":200,"))
        return Fail("demo footer geometry/opacity lost", demo);
    // 子层必须挂在某个已存在图层上（parent >= 0），页脚挂在窗口根（-1）。
    if (Count(demo, "\"parent\":-1") != 2) return Fail("demo root layers wrong", demo);
    if (!Has(demo, "\"kind\":\"drawText\",\"x\":40.00,\"y\":40.00,\"color\":16777215,\"text\":\"GalBox M1b "))
        return Fail("demo text op missing", demo);
    GalBoxTJS2Free(demo);

    GalBoxTJS2Uninstall();
    std::printf("[m1v] all checks passed\nM1V_RESULT=OK\n");
    return 0;
}
