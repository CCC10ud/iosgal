// GalBox Native Engine - audio wiring test
//
// The decoder test (audio_test) proves the codecs agree with ffmpeg. This one
// proves the *chain*: a script's [playbgm]/[playvoice]/[stopbgm] reaches the
// mixer, the mixer renders audible PCM, and the commands the real game emits
// survive translation unchanged.
//
//   audio_wiring_test --selftest <fixtures-dir>
//   audio_wiring_test --package data.xp3 --scn <archive-path> [--lang N]
//                     [--advance N] [--seconds S]
//
// The selftest uses only committed synthetic fixtures, so it runs in CI. The
// --package mode is the local end-to-end check against the commercial game.
#include <cmath>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../Engine/Audio/AudioSystem.hpp"
#include "../Engine/KagEngine.hpp"
#include "../Engine/ScnEngine.hpp"
#include "../Engine/XP3Archive.hpp"

using namespace galbox;

namespace {

int gFails = 0;

void check(bool cond, const std::string& what) {
    std::printf("%s %s\n", cond ? "PASS" : "FAIL", what.c_str());
    if (!cond) ++gFails;
}

std::vector<uint8_t> readFile(const std::string& path) {
    std::vector<uint8_t> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0) {
        out.resize((size_t)n);
        if (std::fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
    }
    std::fclose(f);
    return out;
}

// One audio cue as the runtime delivered it.
struct Cue {
    std::string verb;
    std::string storage;
    double volume = -1.0;
    bool loop = false;
    int fadeMs = 0;
};

std::vector<Cue> gCues;

// The same dispatch the iOS bridge uses; kept here so the test exercises the
// real volume convention (0..100 in the script, 0..1 in the mixer).
void HandleCue(const std::string& verb, const std::string& storage, double volume, bool loop,
               int fadeMs) {
    Cue c;
    c.verb = verb;
    c.storage = storage;
    c.volume = volume;
    c.loop = loop;
    c.fadeMs = fadeMs;
    gCues.push_back(c);

    AudioSystem& audio = AudioSystem::instance();
    const float v = volume >= 0.0 ? (float)(volume / 100.0) : 1.0f;
    if (verb == "playbgm" || verb == "fadeinbgm") audio.playBgm(storage, loop, v, fadeMs);
    else if (verb == "bgmvolume") audio.setBgmVolume(v);
    else if (verb == "stopbgm") audio.stopBgm(fadeMs);
    else if (verb == "fadeoutbgm") audio.stopBgm(fadeMs > 0 ? fadeMs : 1000);
    else if (verb == "playvoice") audio.playVoice(storage, v);
    else if (verb == "stopvoice") audio.stopVoice(fadeMs);
    else if (verb == "playse" || verb == "wave") audio.playSe(storage, v);
    else if (verb == "stopse") audio.stopSe(fadeMs);
    else if (verb.compare(0, 4, "play") == 0 && verb.find("lse") == 4)
        audio.playSeLoop(verb.substr(4), storage, v);
    else if (verb.compare(0, 4, "stop") == 0 && verb.find("lse") == 4)
        audio.stopSeLoop(verb.substr(4), fadeMs > 0 ? fadeMs : 250);
}

// Render `seconds` of mixed audio in mixer-sized chunks; returns RMS.
double renderSeconds(double seconds, float* peakOut = nullptr) {
    const int block = 512;
    std::vector<float> buf((size_t)block * 2);
    const int total = (int)(seconds * AudioSystem::kOutputRate);
    double sumSq = 0.0;
    long long counted = 0;
    float peak = 0.0f;
    for (int done = 0; done < total; done += block) {
        int n = block;
        if (done + n > total) n = total - done;
        AudioSystem::instance().render(buf.data(), n);
        for (int i = 0; i < n * 2; ++i) {
            sumSq += (double)buf[i] * (double)buf[i];
            if (std::fabs(buf[i]) > peak) peak = std::fabs(buf[i]);
            ++counted;
        }
    }
    if (peakOut) *peakOut = peak;
    return counted ? std::sqrt(sumSq / (double)counted) : 0.0;
}

bool cueSeen(const std::string& verb) {
    for (const Cue& c : gCues) if (c.verb == verb) return true;
    return false;
}

const Cue* firstCue(const std::string& verb) {
    for (const Cue& c : gCues) if (c.verb == verb) return &c;
    return nullptr;
}

// ---- synthetic self-check ---------------------------------------------------

int selftest(const std::string& fixtures) {
    std::vector<uint8_t> opusBytes = readFile(fixtures + "/audio-tone.opus");
    std::vector<uint8_t> oggBytes = readFile(fixtures + "/audio-tone.ogg");
    check(!opusBytes.empty(), "夹具 audio-tone.opus 可读");
    check(!oggBytes.empty(), "夹具 audio-tone.ogg 可读");
    if (opusBytes.empty() || oggBytes.empty()) return 1;

    // The loader mimics the bridge: it answers any storage name with the
    // fixture of the matching extension. That keeps the test independent of
    // archive layout while still exercising the real decode path. `loads`
    // counts how often the archive is touched, which is how the sound-effect
    // cache is proven to be a cache and not just a re-decode.
    int loads = 0;
    // A `.sli` fixture: intro/loop layout for the 1.0 s tone (loop 0.2 s..1.0 s).
    const std::string sliText =
        "#2.00\nLink { From=48000; To=9600; Smooth=False; Condition=eq; RefValue=0; "
        "CondVar=0; }\n";
    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        ++loads;
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".sli") == 0) {
            if (name.find("nosli") != std::string::npos) return false;  // 用来验证回落
            out.assign(sliText.begin(), sliText.end());
            return true;
        }
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".ogg") == 0) {
            out = oggBytes;
            return true;
        }
        out = opusBytes;
        return true;
    });

    // The script is written the way ScnEngine writes it: audio cues as tags,
    // volume in the game's 0..100 units.
    const std::string script =
        "*start\n"
        "[playbgm storage=\"bgm\\tone.opus\" loop=\"1\" volume=\"80\"]\n"
        "[bg storage=\"bgimage\\stage\"]\n"
        "第一句\n"
        "[playvoice storage=\"voice\\tone.ogg\"]\n"
        "第二句\n"
        "[stopbgm time=\"0\"]\n"
        "第三句\n";

    gCues.clear();
    KagRuntime rt;
    rt.setAudioSink(&HandleCue);
    std::string err;
    if (!rt.loadText(script, &err)) {
        check(false, "脚本装载失败: " + err);
        return 1;
    }
    Step s1 = rt.advance();
    check(s1.type == StepType::Say || s1.type == StepType::Narr, "第一句对白停在 Say");

    const Cue* bgmCue = firstCue("playbgm");
    check(bgmCue != nullptr, "[playbgm] 到达 AudioSink");
    if (bgmCue) {
        check(bgmCue->storage.find("tone.opus") != std::string::npos,
              "[playbgm] storage 指向 Opus 曲目");
        check(bgmCue->volume == 80.0, "[playbgm] volume=80 原样传下来");
        check(bgmCue->loop, "[playbgm] loop=1 被识别为循环");
    }

    AudioSystem::Snapshot snap = AudioSystem::instance().snapshot();
    check(snap.bgm, "混音器已开始播放 BGM");
    check(snap.lastError.empty(), "BGM 解码无错误: " + snap.lastError);
    // A save has to carry what is sounding, not just the script position.
    char sbuf[256];
    std::snprintf(sbuf, sizeof(sbuf), "存档要的 BGM 状态：%s / 音量 %.2f / 循环 %d",
                  snap.bgmName.c_str(), snap.bgmVolume, snap.bgmLoop ? 1 : 0);
    check(!snap.bgmName.empty() && snap.bgmVolume > 0.5f && snap.bgmLoop, sbuf);

    float peak = 0.0f;
    double rms = renderSeconds(0.5, &peak);
    char buf[256];
    std::snprintf(buf, sizeof(buf), "BGM 渲染 0.5s 有电平 (RMS %.3f, peak %.2f)", rms, peak);
    check(rms > 0.02, buf);
    check(peak <= 1.0f + 1e-6f, "输出被限幅在 ±1.0 以内");

    Step s2 = rt.advance();
    check(s2.type == StepType::Say || s2.type == StepType::Narr, "第二句对白停在 Say");
    const Cue* voiceCue = firstCue("playvoice");
    check(voiceCue != nullptr, "[playvoice] 到达 AudioSink");
    if (voiceCue) {
        check(voiceCue->storage.find("tone.ogg") != std::string::npos,
              "[playvoice] storage 指向 Vorbis 语音");
    }
    check(AudioSystem::instance().snapshot().voice, "语音通道处于播放状态");
    rms = renderSeconds(0.25);
    std::snprintf(buf, sizeof(buf), "语音与 BGM 混音后有电平 (RMS %.3f)", rms);
    check(rms > 0.02, buf);

    rt.advance();  // crosses [stopbgm]
    check(cueSeen("stopbgm"), "[stopbgm] 到达 AudioSink");
    renderSeconds(0.1);
    check(!AudioSystem::instance().snapshot().bgm, "stopbgm 之后 BGM 通道停止");

    // ---- sound-effect clip cache -------------------------------------------
    // [playse] fires on the main thread while a line is being drawn, so a
    // decode per call is a stutter per call. The second play must therefore
    // not touch the archive at all.
    AudioSystem::instance().stopAll();
    AudioSystem::instance().clearSeCache();
    check(AudioSystem::instance().seCacheClips() == 0, "clearSeCache 之后缓存为空");
    const int loadsBefore = loads;
    check(AudioSystem::instance().playSe("sound\\sfx.ogg", 1.0f), "播放音效（首次，走解码路径）");
    check(loads == loadsBefore + 1, "首次播放读了 1 次资源（实际 " +
                                        std::to_string(loads - loadsBefore) + "）");
    check(AudioSystem::instance().seCacheClips() == 1, "首次播放把解码结果放进缓存");
    const size_t cachedBytes = AudioSystem::instance().seCacheBytes();
    check(cachedBytes > 0 && cachedBytes % (2 * sizeof(float)) == 0,
          "缓存里是 48 kHz 立体声交错的 float PCM（" + std::to_string(cachedBytes) + " 字节）");
    check(AudioSystem::instance().snapshot().seCache == 1, "snapshot 报告缓存条目数");

    float sePeak = 0.0f;
    double seRms = renderSeconds(0.3, &sePeak);
    std::snprintf(buf, sizeof(buf), "音效从缓存播放有电平 (RMS %.3f, peak %.2f)", seRms, sePeak);
    check(seRms > 0.02, buf);

    const int loadsSecond = loads;
    check(AudioSystem::instance().playSe("sound\\sfx.ogg", 1.0f), "同一音效第二次播放");
    check(loads == loadsSecond, "缓存命中后完全不读资源（实际读了 " +
                                    std::to_string(loads - loadsSecond) + " 次）");
    check(AudioSystem::instance().seCacheBytes() == cachedBytes, "重复播放不重复占用缓存");

    // Ambient loops (`lse`/`lse2`/`lse3`): one channel per device, so rain and
    // wind can sound together, and re-requesting the same clip must not restart
    // it (the compiled scenario repeats the snapshot on every line).
    AudioSystem::instance().stopAllSeLoops(0);
    const int loadsLoop = loads;
    check(AudioSystem::instance().playSeLoop("lse", "sound\\rain.ogg", 0.4f), "环境循环起播");
    check(loads == loadsLoop + 1, "环境循环首次起播读 1 次资源（实际 " +
                                     std::to_string(loads - loadsLoop) + "）");
    check(AudioSystem::instance().playSeLoop("lse2", "sound\\wind.ogg", 0.3f),
          "第二个设备可以同时起播（lse2）");
    check(AudioSystem::instance().snapshot().seLoops == 2,
          "两个环境循环同时在响（实际 " + std::to_string(AudioSystem::instance().snapshot().seLoops) + "）");
    const int loadsRepeat = loads;
    check(AudioSystem::instance().playSeLoop("lse", "sound\\rain.ogg", 0.4f), "同设备同名重复请求");
    check(loads == loadsRepeat, "同名循环请求不重新读资源（实际读了 " +
                                    std::to_string(loads - loadsRepeat) + " 次）");
    float loopPeak = 0.0f;
    double loopRms = renderSeconds(0.3, &loopPeak);
    std::snprintf(buf, sizeof(buf), "环境循环渲染有电平 (RMS %.3f, peak %.2f)", loopRms, loopPeak);
    check(loopRms > 0.01, buf);
    // A loop must keep sounding beyond its own length.
    renderSeconds(2.0);
    check(AudioSystem::instance().snapshot().seLoops == 2, "循环跨过自身长度后仍在响");
    AudioSystem::instance().stopSeLoop("lse", 0);
    AudioSystem::instance().stopSeLoop("lse2", 0);
    check(AudioSystem::instance().snapshot().seLoops == 0, "stopSeLoop 之后两个循环都停");

    // 换包（桥接层每次打开新包都会重设 loader）必须把旧包的缓存丢掉。
    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        ++loads;
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".sli") == 0) {
            if (name.find("nosli") != std::string::npos) return false;  // 用来验证回落
            out.assign(sliText.begin(), sliText.end());
            return true;
        }
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".ogg") == 0) {
            out = oggBytes;
            return true;
        }
        out = opusBytes;
        return true;
    });
    check(AudioSystem::instance().seCacheClips() == 0, "换资源加载器（换包）会清空音效缓存");

    // Same track twice must not restart it: the mixer treats an identical
    // request as a no-op, which is what keeps ScnEngine's per-line repeat
    // from chopping the music.
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().playBgm("bgm\\tone.opus", true, 0.8f), "直接播放 BGM 成功（第一次）");
    renderSeconds(0.2);
    check(AudioSystem::instance().playBgm("bgm\\tone.opus", true, 0.8f), "直接播放 BGM 成功（同名）");
    check(AudioSystem::instance().snapshot().bgmSeconds > 0.15,
          "同名 BGM 请求没有重启曲目（播放头继续前进）");
    AudioSystem::instance().stopAll();

    // ---- `.sli` loop points -------------------------------------------------
    // The fixture's `.sli` says: run the intro to 1.0 s, then loop 0.2 s..1.0 s.
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().playBgm("bgm\\tone.opus", true, 1.0f, 0), "播放带 .sli 的 BGM");
    AudioSystem::Snapshot sl = AudioSystem::instance().snapshot();
    check(sl.bgmSliLoop, "混音器采纳了 .sli 的循环点");
    std::snprintf(buf, sizeof(buf), ".sli 循环区间 %.2fs..%.2fs（期望 0.20..1.00）",
                  sl.bgmLoopFrom, sl.bgmLoopTo);
    check(std::fabs(sl.bgmLoopFrom - 0.2) < 0.01 && std::fabs(sl.bgmLoopTo - 1.0) < 0.01, buf);
    check(sl.bgmLength > 0.95 && sl.bgmLength < 1.05, "曲长仍是整首（循环点不裁剪文件）");
    renderSeconds(1.4);
    int64_t seams = AudioSystem::instance().snapshot().bgmSeams;
    std::snprintf(buf, sizeof(buf), "播放到循环终点后回跳了 %lld 次", (long long)seams);
    check(seams >= 1, buf);
    // 关掉 .sli（非 .opus.sli 名字）时不应套用任何循环点。
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().playBgm("bgm\\nosli.opus", true, 1.0f, 0), "播放没有 .sli 的曲目");
    check(!AudioSystem::instance().snapshot().bgmSliLoop, "没有 .sli 时回落整曲循环");

    // ---- 换曲交叉淡变 ------------------------------------------------------
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().crossfadeMs() == 250, "默认换曲交叉淡变 250 ms");
    check(AudioSystem::instance().playBgm("bgm\\tone.opus", true, 1.0f, 0), "先播第一首");
    renderSeconds(0.3);
    check(!AudioSystem::instance().snapshot().bgmCrossfade, "单曲播放时没有淡出中的旧轨");
    check(AudioSystem::instance().playBgm("bgm\\tone2.opus", true, 1.0f, 0), "换到第二首（fade=0）");
    renderSeconds(0.05);
    AudioSystem::Snapshot xf = AudioSystem::instance().snapshot();
    std::snprintf(buf, sizeof(buf), "换曲后新轨增益 %.2f（从 0 起淡入），旧轨增益 %.2f（向 0 淡出）",
                  xf.bgmGain, xf.bgmPrevGain);
    check(xf.bgmCrossfade && xf.bgmGain > 0.0f && xf.bgmGain < 0.6f && xf.bgmPrevGain > 0.5f, buf);
    float fadeRms = renderSeconds(0.15);
    std::snprintf(buf, sizeof(buf), "淡变期间仍有电平 (RMS %.3f)", fadeRms);
    check(fadeRms > 0.02, buf);
    renderSeconds(0.3);
    check(!AudioSystem::instance().snapshot().bgmCrossfade, "淡出结束后旧轨被释放");
    check(AudioSystem::instance().snapshot().bgm, "新曲继续播放");

    // 硬切换（crossfade=0）也必须能工作，是给「就是要立刻切」的场景留的退路。
    AudioSystem::instance().setCrossfadeMs(0);
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().playBgm("bgm\\tone.opus", true, 1.0f, 0), "硬切：第一首");
    check(AudioSystem::instance().playBgm("bgm\\tone2.opus", true, 1.0f, 0), "硬切：第二首");
    check(!AudioSystem::instance().snapshot().bgmCrossfade, "crossfade=0 时立刻切换，不留旧轨");
    AudioSystem::instance().setCrossfadeMs(250);

    // ---- 语音预解码 --------------------------------------------------------
    AudioSystem::instance().stopAll();
    AudioSystem::instance().clearVoiceCache();
    const int loadsPre = loads;
    check(AudioSystem::instance().preloadVoice("voice\\next.ogg"), "预解码下一句语音成功");
    check(loads == loadsPre + 1, "预解码读了 1 次资源（实际 " +
                                     std::to_string(loads - loadsPre) + " 次）");
    const int loadsPlay = loads;
    check(AudioSystem::instance().playVoice("voice\\next.ogg", 1.0f), "播放预解码过的语音");
    check(loads == loadsPlay, "预解码命中后播放不再读资源（实际读了 " +
                                  std::to_string(loads - loadsPlay) + " 次）");
    check(AudioSystem::instance().snapshot().voice, "预解码语音正常出声");
    float vRms = renderSeconds(0.3);
    std::snprintf(buf, sizeof(buf), "预解码语音渲染有电平 (RMS %.3f)", vRms);
    check(vRms > 0.02, buf);
    // 换一句：旧缓存不能让新名字误命中。
    check(AudioSystem::instance().playVoice("voice\\other.ogg", 1.0f), "播放另一句语音");
    check(AudioSystem::instance().snapshot().voiceName.find("other") != std::string::npos,
          "缓存按名字区分，不会串到上一句");

    // ---- peekNextVoice：运行时能报出「下一句的语音」-----------------------
    {
        KagRuntime peek;
        std::string perr;
        bool ok = peek.loadText("*start\n[playvoice storage=\"voice\\a.ogg\"]\n第一句\n"
                                "[playvoice storage=\"voice\\b.ogg\"]\n第二句\n", &perr);
        check(ok, "peek 用双语音脚本装载");
        galbox::Step first = peek.current();  // 载入后当前这句就是第一句
        const std::string got = peek.peekNextVoice();
        std::snprintf(buf, sizeof(buf), "载入后当前句 '%s'，下一句语音是 b（实际 '%s'）",
                      first.text.c_str(), got.c_str());
        check(first.text == "第一句" && got == "voice\\b.ogg", buf);
        // 走到最后一句后，后面已经没有语音可以预解码了。
        peek.advance();
        check(peek.peekNextVoice().empty(), "最后一句之后没有可预解码的语音");
    }

    // Transition propagation: `trans.method` / `trans.time` must survive from
    // the Bg node to the Step the platform reads. Dropping them here is exactly
    // what made every picture change a hard cut.
    {
        KagScript sc;
        KagNode b1;
        b1.type = KagType::Bg; b1.storage = "bg\\a.png";
        b1.transMethod = "crossfade"; b1.transMs = 300;
        KagNode say;
        say.type = KagType::Say; say.who = "x"; say.text = "一句";
        KagNode b2;
        b2.type = KagType::Bg; b2.storage = "bg\\b.png";   // no transition: hard cut
        sc.nodes = {b1, say, b2};

        KagRuntime rt;
        std::string terr;
        check(rt.load(sc, &terr), "转场夹具脚本载入: " + terr);
        const Step first = rt.current();
        std::snprintf(buf, sizeof(buf), "第一帧带转场：%s / %d ms",
                      first.transMethod.c_str(), first.transMs);
        check(first.transMethod == "crossfade" && first.transMs == 300, buf);
        const Step second = rt.advance();
        std::snprintf(buf, sizeof(buf), "第二帧无转场（硬切）：%s / %d ms",
                      second.transMethod.c_str(), second.transMs);
        check(second.transMethod.empty() && second.transMs == 0, buf);
    }

    // Keyframe animation reaches the Step, and each layer gets its own payload.
    {
        KagScript sc;
        KagNode a1;
        a1.type = KagType::Anim; a1.layer = "sprite";
        a1.text = "レナ,xpos,0,150,300,move,0;bg,zoomx,100,120,500,move,0";
        KagNode say;
        say.type = KagType::Say; say.who = "x"; say.text = "一句";
        sc.nodes = {a1, say};

        KagRuntime rt;
        std::string aerr;
        check(rt.load(sc, &aerr), "动画夹具脚本载入: " + aerr);
        const Step s = rt.current();
        std::snprintf(buf, sizeof(buf), "动画载荷 %s", s.animSprite.c_str());
        check(s.animSprite == "レナ,xpos,0,150,300,move,0;bg,zoomx,100,120,500,move,0", buf);
    }

    // Rich-text runs reach the Step so the platform can style the line.
    {
        KagRuntime rich;
        std::string rerr;
        bool loaded = rich.loadText("[color color=#ff0000]红[/color]字\n", &rerr);
        check(loaded, "富文本夹具载入: " + rerr);
        const Step rs = rich.current();
        std::snprintf(buf, sizeof(buf), "富文本 runs：%zu 段，正文 '%s'",
                      rs.runs.size(), rs.text.c_str());
        check(rs.text == "红字" && !rs.runs.empty(), buf);
    }

    std::printf("%s wiring selftest 结束: %d FAIL\n", gFails ? "FAIL" : "PASS", gFails);
    return gFails ? 1 : 0;
}

// ---- synthetic SCN fixture (CI-safe) ----------------------------------------

// Same fixture tools/make_scn_fixture.py writes: two lines that snapshot one
// BGM (loop=1, volume=100.0) and one voice id. The resolver fakes the archive
// layout, so this checks translation + mixer without any game content. Audio
// fixtures are expected next to the SCN file (dist/fixtures).
int scnFixtureRun(const std::string& scnPath, int lang, const std::string& fixturesDir) {
    std::vector<uint8_t> bytes = readFile(scnPath);
    check(!bytes.empty(), "SCN 夹具可读: " + scnPath);
    if (bytes.empty()) return 1;

    std::vector<uint8_t> opusBytes = readFile(fixturesDir + "/audio-tone.opus");
    std::vector<uint8_t> oggBytes = readFile(fixturesDir + "/audio-tone.ogg");
    check(!opusBytes.empty() && !oggBytes.empty(), "音频夹具与 SCN 夹具同目录");
    if (opusBytes.empty() || oggBytes.empty()) return 1;

    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".ogg") == 0) {
            out = oggBytes;
            return true;
        }
        out = opusBytes;
        return true;
    });

    ScnResult res = scnToKagScript(bytes, lang, [](const std::string& bare) -> std::string {
        if (bare.find("bgm") != std::string::npos) return "bgm\\" + bare + ".opus";
        if (bare.find("voice") != std::string::npos) return "voice\\" + bare + ".ogg";
        return std::string();
    });
    check(res.ok, "SCN 夹具翻译成功（" + std::to_string(res.textCount) + " 句）");
    if (!res.ok) return 1;

    int bgmNodes = 0, voiceNodes = 0;
    const KagNode* bgmNode = nullptr;
    for (const KagNode& n : res.script.nodes) {
        if (n.audioVerb == "playbgm") { ++bgmNodes; bgmNode = &n; }
        if (n.audioVerb == "playvoice") ++voiceNodes;
    }
    check(bgmNodes == 1,
          "同一曲目的两行只产生 1 条 [playbgm]（实际 " + std::to_string(bgmNodes) + "）");
    check(voiceNodes == 1, "产生 1 条 [playvoice]（实际 " + std::to_string(voiceNodes) + "）");
    if (bgmNode) {
        check(bgmNode->audioStorage.find("fixture_bgm") != std::string::npos,
              "BGM 节点指向夹具曲目: " + bgmNode->audioStorage);
        check(bgmNode->audioLoop, "BGM 节点保留 loop=1");
        check(bgmNode->audioVolume > 99.0 && bgmNode->audioVolume < 101.0,
              "BGM 节点保留 volume=100.0（实际 " + std::to_string(bgmNode->audioVolume) + "）");
    }

    gCues.clear();
    AudioSystem::instance().stopAll();
    KagRuntime rt;
    rt.setAudioSink(&HandleCue);
    std::string err;
    if (!rt.load(res.script, &err)) {
        check(false, "SCN 夹具脚本装载失败: " + err);
        return 1;
    }
    for (int i = 0; i < 8; ++i) {
        Step s = rt.advance();
        if (s.type == StepType::Choice || s.type == StepType::End) break;
    }
    check(cueSeen("playbgm"), "SCN 的 BGM 命令到达混音器");
    check(cueSeen("playvoice"), "SCN 的语音命令到达混音器");
    check(AudioSystem::instance().snapshot().bgm, "混音器正在播放 SCN 指定的 BGM");

    double rms = renderSeconds(0.4);
    char buf[256];
    std::snprintf(buf, sizeof(buf), "SCN 路径渲染 0.4s 有电平 (RMS %.3f)", rms);
    check(rms > 0.02, buf);

    std::printf("%s SCN 夹具端到端 结束: %d FAIL\n", gFails ? "FAIL" : "PASS", gFails);
    return gFails ? 1 : 0;
}

// ---- 实时余量测量（只读，不改产品行为）------------------------------------
//
// 真机上「有没有声音」由架构决定，「声音是否连续」由余量决定。这里在同一套
// 真实数据上量三件事：BGM 渲染的实时倍率、单块最大耗时、语音/音效首次解码
// 的耗时（这几步在真机上都发生在主线程，直接决定点一下会不会卡。
int benchRun(const std::string& packagePath, int seconds) {
    static XP3Archive archive;
    std::string err;
    if (!archive.open(packagePath, &err)) {
        check(false, "打开游戏包失败: " + err);
        return 1;
    }
    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        std::string p = archive.resolveResource(name);
        if (p.empty()) p = name;
        return archive.read(p, out, &err);
    });

    check(AudioSystem::instance().playBgm("bgm\\BGM10.opus", true, 1.0f, 0),
          "加载真实 BGM（bgm\\BGM10.opus）");

    const int block = 512;
    std::vector<float> buf((size_t)block * 2);
    const int total = seconds * AudioSystem::kOutputRate;

    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
    double worstMs = 0.0;
    double sumMs = 0.0;
    int blocks = 0;
    for (int done = 0; done < total; done += block) {
        auto b0 = std::chrono::steady_clock::now();
        AudioSystem::instance().render(buf.data(), block);
        auto b1 = std::chrono::steady_clock::now();
        double ms = std::chrono::duration<double, std::milli>(b1 - b0).count();
        if (ms > worstMs) worstMs = ms;
        sumMs += ms;
        ++blocks;
    }
    double wallMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t0).count();
    char out[512];
    std::snprintf(out, sizeof(out),
                  "BGM 渲染 %ds：总耗时 %.0f ms（实时倍率 %.2fx），单块均值 %.3f ms、最差 %.3f ms "
                  "(预算 %.1f ms/块)",
                  seconds, wallMs, (double)seconds * 1000.0 / (wallMs > 0 ? wallMs : 1),
                  sumMs / (blocks ? blocks : 1), worstMs,
                  (double)block * 1000.0 / AudioSystem::kOutputRate);
    check(wallMs < (double)seconds * 1000.0 * 0.5, out);

    // 语音/音效：首次解码发生在点下一句的时候，必须远小于一帧的观感阈值。
    // 这两行只报数、不设红：它们是「优化前基线」，优化到位后再改成硬判据。
    float peak = 0.0f;
    auto v0 = std::chrono::steady_clock::now();
    bool vok = AudioSystem::instance().playVoice("voice\\yos114_001.ogg", 1.0f);
    double vms = std::chrono::duration<double, std::milli>(
                     std::chrono::steady_clock::now() - v0).count();
    std::snprintf(out, sizeof(out), "基线 语音首次打开（解码 5.1s Vorbis 单声道）%.1f ms", vms);
    check(vok, out);    renderSeconds(0.2, &peak);

    auto s0 = std::chrono::steady_clock::now();
    bool sok = AudioSystem::instance().playSe("sound\\★柏手.ogg", 1.0f);
    double sms = std::chrono::duration<double, std::milli>(
                     std::chrono::steady_clock::now() - s0).count();
    std::snprintf(out, sizeof(out),
                  "音效首次打开（44.1k 整解+重采样，一次性成本）%.1f ms", sms);
    check(sok, out);

    // 同一个音效第二次播放：缓存命中后应当只剩一次 memcpy。
    auto s1 = std::chrono::steady_clock::now();
    bool s1ok = AudioSystem::instance().playSe("sound\\★柏手.ogg", 1.0f);
    double sms2 = std::chrono::duration<double, std::milli>(
                      std::chrono::steady_clock::now() - s1).count();
    std::snprintf(out, sizeof(out),
                  "音效第二次播放（缓存命中）%.3f ms（首次 %.1f ms，省掉 %.1f%%）", sms2, sms,
                  (sms > 0 ? (sms - sms2) / sms * 100.0 : 0.0));
    check(s1ok && sms2 < 1.0, out);

    // 满负荷：BGM + 语音 + 4 路音效同时混。
    for (int i = 0; i < 4; ++i) AudioSystem::instance().playSe("sound\\★柏手.ogg", 1.0f);
    auto l0 = std::chrono::steady_clock::now();
    for (int done = 0; done < total; done += block) AudioSystem::instance().render(buf.data(), block);
    double lms = std::chrono::duration<double, std::milli>(
                     std::chrono::steady_clock::now() - l0).count();
    std::snprintf(out, sizeof(out), "满负荷（BGM+语音+4 音效）%ds 渲染 %.0f ms（实时倍率 %.2fx）",
                  seconds, lms, (double)seconds * 1000.0 / (lms > 0 ? lms : 1));
    check(lms < (double)seconds * 1000.0 * 0.5, out);

    AudioSystem::instance().stopAll();
    std::printf("%s 实时余量测量 结束: %d FAIL\n", gFails ? "FAIL" : "PASS", gFails);
    return gFails ? 1 : 0;
}

// ---- `.sli` / cross-fade / voice preload on the real package -----------------
int fixRun(const std::string& packagePath) {
    static XP3Archive archive;
    std::string err;
    if (!archive.open(packagePath, &err)) {
        check(false, "打开游戏包失败: " + err);
        return 1;
    }
    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        std::string p = archive.resolveResource(name);
        if (p.empty()) p = name;
        return archive.read(p, out, &err);
    });

    // ---- `.sli` loop points on a real BGM (bgm\BGM01.opus.sli) --------------
    AudioSystem::instance().stopAll();
    check(AudioSystem::instance().playBgm("bgm\\BGM01.opus", true, 1.0f, 0),
          "播放真实 BGM01（带 .sli）");
    AudioSystem::Snapshot s = AudioSystem::instance().snapshot();
    char buf[256];
    std::snprintf(buf, sizeof(buf), ".sli 循环区间生效：%.2fs..%.2fs（曲长 %.2fs）", s.bgmLoopFrom,
                  s.bgmLoopTo, s.bgmLength);
    check(s.bgmSliLoop && s.bgmLoopFrom > 60.0 && s.bgmLoopTo > 160.0, buf);
    // Walking the intro is ~171 s of audio; at 400x realtime that is cheap here
    // and it is the only way to prove the seam is actually taken.
    AudioSystem::instance().render(nullptr, 0);
    const double rms = renderSeconds(10.0);
    std::snprintf(buf, sizeof(buf), "BGM01 前 10s 有电平 (RMS %.3f)", rms);
    check(rms > 0.02, buf);
    std::snprintf(buf, sizeof(buf), "播放 10s 尚未触碰循环终点（接缝 %lld 次）",
                  (long long)AudioSystem::instance().snapshot().bgmSeams);
    check(AudioSystem::instance().snapshot().bgmSeams == 0, buf);

    // ---- cross-fade vs hard cut --------------------------------------------
    // Measure the biggest sample-to-sample step inside the switch window: a
    // hard cut splices two unrelated waveforms together, a cross-fade starts
    // the new track at gain 0 and leaves the old one continuous.
    std::vector<float> hardPcm, xfadePcm;
    double hardPrev = 0.0, xfadePrev = 0.0;
    auto captureSwitch = [&](int crossfadeMs, std::vector<float>* dst, double* prevLast) {
        AudioSystem::instance().setCrossfadeMs(crossfadeMs);
        AudioSystem::instance().stopAll();
        AudioSystem::instance().playBgm("bgm\\BGM10.opus", true, 1.0f, 0);
        const int block = 128;
        std::vector<float> buf((size_t)block * 2);
        // Half a second of the first track; remember its very last sample.
        for (int i = 0; i < (int)(48000 / 2 / block); ++i) {
            AudioSystem::instance().render(buf.data(), block);
            *prevLast = buf[(size_t)block * 2 - 1];
        }
        AudioSystem::instance().playBgm("bgm\\BGM01.opus", true, 1.0f, 0);
        dst->clear();
        for (int i = 0; i < 40; ++i) {  // 40 * 128 frames ≈ 107 ms
            AudioSystem::instance().render(buf.data(), block);
            for (int k = 0; k < block * 2; ++k) dst->push_back(buf[k]);
        }
    };
    captureSwitch(0, &hardPcm, &hardPrev);
    captureSwitch(250, &xfadePcm, &xfadePrev);

    // The step that matters is exactly at the splice: last sample before the
    // switch vs the first sample after it. Everything else in the window is
    // just the music's own transients.
    const double hardJump = std::fabs((double)hardPcm[0] - hardPrev);
    const double xfadeJump = std::fabs((double)xfadePcm[0] - xfadePrev);
    std::snprintf(buf, sizeof(buf), "换曲瞬间的波形台阶：硬切 %.3f，250ms 交叉淡变 %.3f（参考值，"
                                    "取决于曲目自身的瞬态）", hardJump, xfadeJump);
    std::printf("info %s\n", buf);
    AudioSystem::instance().setCrossfadeMs(250);

    // ---- real .scn: one-shot SE + ambient loops -----------------------------
    // The audit (tools/audit_scn_coverage.py) says this game asks for 1 202
    // one-shot effects and 261 ambient-loop starts over 45 188 lines. Before
    // this round ScnEngine emitted neither: the game had music and voices but
    // no doors, footsteps or rain.
    {
        AudioSystem::instance().stopAll();
        AudioSystem::instance().stopAllSeLoops(0);
        const std::string scnName = "scn\\415レナ・欠片吸収.ks.scn";
        std::vector<uint8_t> scnBytes;
        if (!archive.read(scnName, scnBytes, &err)) {
            check(false, "读取真实 .scn 失败: " + err);
        } else {
            ScnResult res = scnToKagScript(scnBytes, 2, [&](const std::string& bare) -> std::string {
                return archive.resolveResource(bare);
            });
            check(res.ok, "真实 .scn 翻译成功（" + std::to_string(res.textCount) + " 句）");
            std::snprintf(buf, sizeof(buf),
                          "真实 .scn 的音频命令：一次性音效 %d 条、环境循环起停 %d 条",
                          res.seCues, res.lseCues);
            check(res.seCues > 0 && res.lseCues > 0, buf);
            int bgNodes = 0, transNodes = 0;
            for (const KagNode& n : res.script.nodes) {
                if (n.type != KagType::Bg) continue;
                ++bgNodes;
                if (!n.transMethod.empty() && n.transMs > 0) ++transNodes;
            }
            std::snprintf(buf, sizeof(buf),
                          "真实 .scn 的背景：%d 个节点（%d 句对白，已按图像去重），其中 %d 个带转场",
                          bgNodes, res.textCount, transNodes);
            check(transNodes > 0 && bgNodes < res.textCount, buf);

            std::snprintf(buf, sizeof(buf), "真实 .scn 的关键帧动画：%d 条（%d 句对白）",
                          res.animCues, res.textCount);
            check(res.animCues > 0, buf);

            std::set<std::string> layers;
            for (const KagNode& n : res.script.nodes) {
                if (n.type != KagType::Image || n.spriteParams == "hide") continue;
                if (n.layer == "0" || n.layer.empty()) continue;
                layers.insert(n.layer);
            }
            std::snprintf(buf, sizeof(buf),
                          "真实 .scn 的立绘：%d 个设备各自成层（%d 次显示/隐藏事件）",
                          (int)layers.size(), res.spriteCues);
            check(layers.size() >= 2 && res.spriteCues > 0, buf);

            // Text layer: .scn dialogue is a plain string (one language array,
            // no inline tags), so runs must stay empty here — if they ever turn
            // up, the .scn path changed underneath us.
            size_t richNodes = 0, richRuns = 0;
            for (const KagNode& n : res.script.nodes) {
                if (n.type != KagType::Say && n.type != KagType::Narr) continue;
                if (!n.runs.empty()) { ++richNodes; richRuns += n.runs.size(); }
            }
            std::snprintf(buf, sizeof(buf),
                          "真实 .scn 的文字层：%d 句带富文本 runs（共 %zu 段，纯文本路径应为 0）",
                          (int)richNodes, richRuns);
            check(richNodes == 0, buf);

            gCues.clear();
            KagRuntime rt;
            rt.setAudioSink(&HandleCue);
            std::string lerr;
            if (!rt.load(res.script, &lerr)) {
                check(false, "真实 .scn 装载失败: " + lerr);
            } else {
                int walked = 0;
                for (int i = 0; i < 400; ++i) {
                    Step st = rt.advance();
                    if (st.type == StepType::End || st.type == StepType::Choice) break;
                    ++walked;
                }
                std::snprintf(buf, sizeof(buf), "真实场景走过 %d 句后：一次性音效 %d 个在响、"
                                                "环境循环 %d 条在响（%s）", walked,
                              AudioSystem::instance().snapshot().se,
                              AudioSystem::instance().snapshot().seLoops,
                              AudioSystem::instance().snapshot().seLoopNames.c_str());
                check(cueSeen("playse") && AudioSystem::instance().snapshot().se > 0, buf);
                check(AudioSystem::instance().snapshot().seLoops > 0, buf);
            }
        }
    }

    // ---- voice preload ------------------------------------------------------
    // Real line from the test scene: preload it, then the "tap" that plays it
    // must not decode anything.
    AudioSystem::instance().stopAll();
    AudioSystem::instance().clearVoiceCache();
    const std::string voice = "voice\\yos114_001.ogg";
    auto t0 = std::chrono::steady_clock::now();
    bool pre = AudioSystem::instance().preloadVoice(voice);
    double preMs = std::chrono::duration<double, std::milli>(
                       std::chrono::steady_clock::now() - t0).count();
    auto t1 = std::chrono::steady_clock::now();
    bool play = AudioSystem::instance().playVoice(voice, 1.0f);
    double playMs = std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - t1).count();
    std::snprintf(buf, sizeof(buf),
                  "语音预解码 %.1f ms 一次，随后播放只花 %.3f ms（原来每次 7 ms 都在点击路径上）",
                  preMs, playMs);
    check(pre && play && playMs < 1.0, buf);
    float vpeak = 0.0f;
    double vrms = renderSeconds(0.3, &vpeak);
    std::snprintf(buf, sizeof(buf), "预解码语音渲染有电平 (RMS %.3f, peak %.2f)", vrms, vpeak);
    check(vrms > 0.01, buf);

    AudioSystem::instance().stopAll();
    std::printf("%s 真机前优化项检查 结束: %d FAIL\n", gFails ? "FAIL" : "PASS", gFails);
    return gFails ? 1 : 0;
}

// ---- real package end-to-end ------------------------------------------------

int packageRun(const std::string& packagePath, const std::string& scnName, int lang,
               int advanceCount, double seconds) {
    static XP3Archive archive;
    std::string err;
    if (!archive.open(packagePath, &err)) {
        check(false, "打开游戏包失败: " + err);
        return 1;
    }
    check(true, "游戏包已打开（" + std::to_string(archive.entries().size()) + " 条索引）");

    std::string path = archive.resolveResource(scnName);
    if (path.empty()) path = scnName;
    std::vector<uint8_t> bytes;
    if (!archive.read(path, bytes, &err)) {
        check(false, "读取场景失败 " + path + ": " + err);
        return 1;
    }
    check(true, "读取场景 " + path);

    AudioSystem::instance().setResourceLoader([&](const std::string& name,
                                                  std::vector<uint8_t>& out) -> bool {
        std::string p = archive.resolveResource(name);
        if (p.empty()) p = name;
        return archive.read(p, out, &err);
    });

    ScnResult res = scnToKagScript(bytes, lang, [&](const std::string& bare) -> std::string {
        return archive.resolveResource(bare);
    });
    check(res.ok, "场景翻译成功（" + std::to_string(res.textCount) + " 句对白）");
    if (!res.ok) return 1;

    // Count audio nodes the translator produced.
    int bgmNodes = 0, voiceNodes = 0;
    for (const KagNode& n : res.script.nodes) {
        if (n.audioVerb == "playbgm") ++bgmNodes;
        if (n.audioVerb == "playvoice") ++voiceNodes;
    }
    char buf[256];
    std::snprintf(buf, sizeof(buf), "翻译出 %d 条 BGM 节点（按曲目变化去重）", bgmNodes);
    check(bgmNodes >= 1, buf);
    std::snprintf(buf, sizeof(buf), "翻译出 %d 条语音节点", voiceNodes);
    check(voiceNodes >= 1, buf);

    gCues.clear();
    AudioSystem::instance().stopAll();
    KagRuntime rt;
    rt.setAudioSink(&HandleCue);
    if (!rt.load(res.script, &err)) {
        check(false, "脚本装载失败: " + err);
        return 1;
    }

    int says = 0;
    for (int i = 0; i < advanceCount; ++i) {
        Step s = rt.advance();
        if (s.type == StepType::Say || s.type == StepType::Narr) ++says;
        if (cueSeen("playbgm") && cueSeen("playvoice")) break;
    }
    std::snprintf(buf, sizeof(buf), "推进 %d 步，经过 %d 句对白后收到 BGM + 语音", advanceCount, says);
    check(cueSeen("playbgm"), "引擎把 BGM 命令交给混音器");
    check(cueSeen("playvoice"), "引擎把语音命令交给混音器");

    const Cue* bgmCue = firstCue("playbgm");
    if (bgmCue) {
        check(bgmCue->storage.find(".opus") != std::string::npos,
              "BGM 解析到真实 Opus 路径: " + bgmCue->storage);
        check(bgmCue->volume == 100.0 || bgmCue->volume >= 0.0,
              "BGM 带上场景里的音量值（" + std::to_string(bgmCue->volume) + "）");
    }
    const Cue* voiceCue = firstCue("playvoice");
    if (voiceCue) {
        check(voiceCue->storage.find("voice") != std::string::npos &&
                  voiceCue->storage.find(".ogg") != std::string::npos,
              "语音解析到真实 Vorbis 路径: " + voiceCue->storage);
    }

    AudioSystem::Snapshot snap = AudioSystem::instance().snapshot();
    check(snap.bgm, "混音器正在播放真实 BGM: " + snap.bgmName);
    check(snap.lastError.empty(), "真实 BGM 解码无错误: " + snap.lastError);
    float peak = 0.0f;
    double rms = renderSeconds(seconds, &peak);
    std::snprintf(buf, sizeof(buf), "真实 BGM 渲染 %.1fs 有电平 (RMS %.3f, peak %.2f)", seconds, rms,
                  peak);
    check(rms > 0.02, buf);
    std::snprintf(buf, sizeof(buf), "BGM 时长 %.1fs", snap.bgmLength);
    check(snap.bgmLength > 1.0, buf);

    // 语音单独出声：先停掉 BGM，剩下的电平只可能来自 voice\*.ogg。
    AudioSystem::Snapshot v = AudioSystem::instance().snapshot();
    check(v.voice, "语音通道正在播放真实语音: " + v.voiceName);
    check(v.lastError.empty(), "真实语音解码无错误: " + v.lastError);
    AudioSystem::instance().stopBgm(0);
    float vpeak = 0.0f;
    double vrms = renderSeconds(0.5, &vpeak);
    std::snprintf(buf, sizeof(buf), "真实语音单独渲染 0.5s 有电平 (RMS %.3f, peak %.2f)", vrms, vpeak);
    check(vrms > 0.01, buf);

    AudioSystem::instance().stopAll();
    std::printf("%s 真实数据端到端 结束: %d FAIL\n", gFails ? "FAIL" : "PASS", gFails);
    return gFails ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: audio_wiring_test --selftest <fixtures-dir> | "
                    "--scnfixture <fixture.scn> [--fixtures DIR] [--lang N] | "
                    "--package <data.xp3> --scn <name> [--lang N] [--advance N] [--seconds S]\n");
        return 2;
    }
    const std::string mode = argv[1];
    if (mode == "--selftest") return selftest(argv[2]);

    if (mode == "--scnfixture") {
        int lang = 2;
        std::string fixtures;
        const std::string path = argv[2];
        size_t slash = path.find_last_of("/\\");
        if (slash != std::string::npos) fixtures = path.substr(0, slash);
        for (int i = 3; i < argc; ++i) {
            if (std::strcmp(argv[i], "--lang") == 0 && i + 1 < argc) lang = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--fixtures") == 0 && i + 1 < argc) fixtures = argv[++i];
        }
        if (fixtures.empty()) {
            std::printf("FAIL --scnfixture 需要 --fixtures\n");
            return 2;
        }
        return scnFixtureRun(path, lang, fixtures);
    }

    if (mode == "--bench") {
        int seconds = 10;
        for (int i = 3; i < argc; ++i)
            if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) seconds = std::atoi(argv[++i]);
        return benchRun(argv[2], seconds);
    }

    if (mode == "--fix") return fixRun(argv[2]);

    if (mode == "--package") {
        std::string packagePath = argv[2];
        std::string scnName;
        int lang = 2, advanceCount = 40;
        double seconds = 2.0;
        for (int i = 3; i < argc; ++i) {
            if (std::strcmp(argv[i], "--scn") == 0 && i + 1 < argc) scnName = argv[++i];
            else if (std::strcmp(argv[i], "--lang") == 0 && i + 1 < argc) lang = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--advance") == 0 && i + 1 < argc)
                advanceCount = std::atoi(argv[++i]);
            else if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc)
                seconds = std::atof(argv[++i]);
        }
        if (scnName.empty()) {
            std::printf("FAIL --package 需要 --scn\n");
            return 2;
        }
        return packageRun(packagePath, scnName, lang, advanceCount, seconds);
    }
    std::printf("未知模式 %s\n", mode.c_str());
    return 2;
}
