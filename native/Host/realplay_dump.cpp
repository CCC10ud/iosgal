// realplay_dump.cpp — 自验用：把「真包 → 游戏自己的引擎 → 场景图」逐帧落盘。
//
// 与 app 侧 GBEngineBridge.openPackage 同口径：
//   包内 system/ 优先（不忽略游戏 system）、保活引擎、宿主读开启。
// 每点一次就把 GalBoxTJS2VisualSnapshot() 原样写成 frames/fNNN.json，
// 平台无关的离线渲染器据此合成 PNG —— 这样「能不能看见画面」不再靠推断。
//
// 用法：realplay_dump <包目录> <输出目录> [点击次数] [stageW] [stageH]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>

#include "XP3Archive.hpp"
#include "HostBridge.h"

namespace TJS { void GalBoxSetLenientClassPropGet(bool on); void GalBoxSetLenientObjClosure(bool on); }
extern "C" char *GalBoxTJS2EvalRetained(const char *script);
extern "C" void GalBoxTJS2SetSoundSink(
    void *ctx, void (*fn)(void *, const char *, const char *, double, int));

static std::string Field(const std::string &j, const char *key) {
    std::string pat = std::string("\"") + key + "\":";
    size_t p = j.find(pat);
    if (p == std::string::npos) return "";
    p += pat.size();
    size_t e = p;
    if (p < j.size() && j[p] == '"') {
        ++p; e = p;
        while (e < j.size() && j[e] != '"') { if (j[e] == '\\') ++e; ++e; }
        return j.substr(p, e - p);
    }
    while (e < j.size() && j[e] != ',' && j[e] != '}') ++e;
    return j.substr(p, e - p);
}

static int gCues = 0;
static FILE *gCueLog = nullptr;
static void SoundSink(void *, const char *verb, const char *storage,
                      double volume, int loop) {
    ++gCues;
    if (gCueLog)
        std::fprintf(gCueLog, "%s\t%s\t%.3f\t%d\n",
                     verb ? verb : "", storage ? storage : "", volume, loop);
}

static int CountSub(const std::string &s, const char *needle) {
    int n = 0; size_t p = 0; size_t len = std::strlen(needle);
    while ((p = s.find(needle, p)) != std::string::npos) { ++n; p += len; }
    return n;
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::printf("usage: realplay_dump <packdir> <outdir> [taps] [w] [h]\n");
        return 2;
    }
    const char *dir = argv[1];
    const std::string out = argv[2];
    const int taps = argc > 3 ? std::atoi(argv[3]) : 40;
    const int sw = argc > 4 ? std::atoi(argv[4]) : 1920;
    const int sh = argc > 5 ? std::atoi(argv[5]) : 1440;
    mkdir(out.c_str(), 0755);
    const std::string fdir = out + "/frames";
    mkdir(fdir.c_str(), 0755);
    const std::string save = out + "/save";
    mkdir(save.c_str(), 0755);
    gCueLog = std::fopen((out + "/audio_cues.tsv").c_str(), "w");

    galbox::XP3Archive arc;
    std::string err;
    if (!arc.open(dir, &err)) {
        std::printf("[rp] open failed: %s\n", err.c_str());
        return 3;
    }
    std::printf("[rp] entries=%zu dirMode=%d\n", arc.count(),
                arc.isDirectoryMode() ? 1 : 0);

    if (!GalBoxTJS2Install(&arc, save.c_str(), "")) {
        std::printf("[rp] install failed\n");
        return 3;
    }
    GalBoxTJS2SetScreenSize(sw, sh);
    GalBoxTJS2SetIgnoreGameSystem(0);
    GalBoxTJS2SetGameSystemFirst(1);
    GalBoxTJS2SetRetainEngine(1);
    GalBoxTJS2SetEvalStorageEnabled(1);
    GalBoxTJS2SetIdlePumpEnabled(1);
    TJS::GalBoxSetLenientClassPropGet(true);
    // M219：非对象接收者的 `AsObjectClosure` 统一按空闭包处理（可选开关）。
    TJS::GalBoxSetLenientObjClosure(true);
    GalBoxTJS2SetSoundSink(nullptr, &SoundSink);

    char *boot = GalBoxTJS2ExecScript("startup.tjs", "");
    if (!boot) { std::printf("[rp] no boot json\n"); return 4; }
    const std::string bj = boot;
    GalBoxTJS2Free(boot);
    {
        FILE *f = std::fopen((out + "/boot.json").c_str(), "w");
        if (f) { std::fwrite(bj.data(), 1, bj.size(), f); std::fclose(f); }
    }
    std::printf("[rp] boot ok=%s calls=%s autoPath=%s bc=%s fatal=%s\n",
                Field(bj, "ok").c_str(), Field(bj, "execStorageCalls").c_str(),
                Field(bj, "autoPathCount").c_str(),
                Field(bj, "byteCodeLoads").c_str(),
                Field(bj, "fatal").c_str());

    // 自验探针：包目录里放一个 __probe.tjs，启动后执行它，用 Debug.notice
    // 把游戏自己的状态打出来（GALBOX_DEBUG_ECHO=1 回显）。
    const char *probePath = std::getenv("GALBOX_PROBE");
    if (probePath && *probePath) {
        FILE *pf = std::fopen(probePath, "rb");
        if (pf) {
            std::string body;
            char buf[4096];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof(buf), pf)) > 0) body.append(buf, n);
            std::fclose(pf);
            char *pj = GalBoxTJS2EvalRetained(body.c_str());
            if (pj) {
                std::printf("[rp] probe %s\n", pj);
                GalBoxTJS2Free(pj);
            }
        } else {
            std::printf("[rp] probe file missing: %s\n", probePath);
        }
    }

    FILE *index = std::fopen((out + "/frames.tsv").c_str(), "w");
    if (index)
        std::fprintf(index, "frame\tlayers\timgs\ttextOps\tfillOps\tdialog\tseg\tlast\tcues\n");

    for (int i = 0; i <= taps; ++i) {
        // 每帧先泵时间（转场/定时器），再落快照；点击后同样补一泵。
        GalBoxTJS2Pump(400);
        bool didTap = false;   // M292：这一帧到底有没有真点击（taps.log 只记真的）
        if (i > 0) {
            // M259：按坐标点一次（自验标题菜单的触屏命中用）：
            //   GALBOX_TAPAT="167,355" GALBOX_TAPAT_FRAME=1
            const char *tat = std::getenv("GALBOX_TAPAT");
            int tatFrame = 1;
            if (const char *f = std::getenv("GALBOX_TAPAT_FRAME")) tatFrame = std::atoi(f);
            if (tat && i == tatFrame) {
                double tx = 0, ty = 0;
                std::sscanf(tat, "%lf,%lf", &tx, &ty);
                GalBoxTJS2TapAt(tx, ty);
                didTap = true;
                std::printf("[rp] tapat %.0f,%.0f\n", tx, ty);
            }
            // M280：整段「玩家操作脚本」：`GALBOX_TAPS="3:167,355;40:1868,1044;..."`。
            // 一个分号一组 `帧:横,纵`，按帧号触发 —— 验收一条完整游玩流程
            // （新游戏→推进→菜单→存档→读档→历史）不可能只靠三个点。
            // M292：`起-止:横,纵` 表示「每帧点一次」的连点段。P1 修好之后
            // 剧情不再自己走，推进只能由真点击驱动，连点段就是「玩家一直在点」。
            if (const char *tapsAll = std::getenv("GALBOX_TAPS")) {
                std::string all(tapsAll);
                std::size_t pos = 0;
                while (pos < all.size()) {
                    const std::size_t semi = all.find(';', pos);
                    const std::string item = all.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
                    pos = (semi == std::string::npos) ? all.size() : semi + 1;
                    int fr = 0, fr2 = -1; double tx2 = 0, ty2 = 0;
                    if (std::sscanf(item.c_str(), "%d-%d:%lf,%lf", &fr, &fr2, &tx2, &ty2) == 4) {
                        if (i >= fr && i <= fr2) {
                            GalBoxTJS2TapAt(tx2, ty2);
                            didTap = true;
                            std::printf("[rp] tapscript %d- %d:%.0f,%.0f\n", fr, fr2, tx2, ty2);
                        }
                    } else if (std::sscanf(item.c_str(), "%d:%lf,%lf", &fr, &tx2, &ty2) == 3 && i == fr) {
                        GalBoxTJS2TapAt(tx2, ty2);
                        didTap = true;
                        std::printf("[rp] tapscript %d:%.0f,%.0f\n", fr, tx2, ty2);
                    }
                }
            }
            // M271：多点点按。`GALBOX_TAPAT2="frame:x,y"`（可再用
            // `GALBOX_TAPAT3`、`GALBOX_TAPAT4`），一次跑里就能先点「新游戏」、
            // 再点右下角「菜单」、再点「存档」—— 单点 harness 没法验二级面板。
            for (int k2 = 2; k2 <= 4; ++k2) {
                char env2[32];
                std::snprintf(env2, sizeof(env2), "GALBOX_TAPAT%d", k2);
                const char *t2 = std::getenv(env2);
                if (!t2) continue;
                int fr = 0;
                double x2 = 0, y2 = 0;
                if (std::sscanf(t2, "%d:%lf,%lf", &fr, &x2, &y2) == 3 && i == fr) {
                    GalBoxTJS2TapAt(x2, y2);
                    didTap = true;
                    std::printf("[rp] tapat%d %d:%.0f,%.0f\n", k2, fr, x2, y2);
                }
            }
            char *t = GalBoxTJS2AdvanceTap();
            if (t && !didTap) { GalBoxTJS2Free(t); t = nullptr; }
            if (t) {
                FILE *tf = std::fopen((out + "/taps.log").c_str(), "a");
                if (tf) { std::fprintf(tf, "== tap %d ==\n%s\n", i, t); std::fclose(tf); }
                if (i <= 3 || i == taps)
                    std::printf("[rp] tap%d %.700s\n", i, t);
                GalBoxTJS2Free(t);
            }
        }
        char *snap = GalBoxTJS2VisualSnapshot();
        if (!snap) { std::printf("[rp] frame %d: no snapshot\n", i); break; }
        const std::string sj = snap;
        GalBoxTJS2Free(snap);
        char name[512];
        std::snprintf(name, sizeof(name), "%s/f%03d.json", fdir.c_str(), i);
        FILE *f = std::fopen(name, "w");
        if (f) { std::fwrite(sj.data(), 1, sj.size(), f); std::fclose(f); }
        const int layers = CountSub(sj, "\"seq\":");
        const int imgs = CountSub(sj, "\"image\":{");
        const int text = CountSub(sj, "\"drawText\"");
        const int fill = CountSub(sj, "\"fillRect\"");
        std::printf("[rp] f%03d layers=%d imgs=%d text=%d fill=%d dialog=%s seg=%s cues=%d last=%s\n",
                    i, layers, imgs, text, fill,
                    Field(sj, "dialogLines").c_str(), Field(sj, "scnSegs").c_str(),
                    gCues, Field(sj, "lastDialog").c_str());
        if (index)
            std::fprintf(index, "%d\t%d\t%d\t%d\t%d\t%s\t%s\t%s\t%d\n",
                         i, layers, imgs, text, fill,
                         Field(sj, "dialogLines").c_str(),
                         Field(sj, "scnSegs").c_str(),
                         Field(sj, "lastDialog").c_str(), gCues);
    }
    if (index) std::fclose(index);
    if (gCueLog) std::fclose(gCueLog);
    std::printf("[rp] done: %d frames, %d audio cues -> %s\n", taps + 1, gCues, out.c_str());
    GalBoxTJS2Uninstall();
    arc.close();
    return 0;
}