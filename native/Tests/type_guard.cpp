// Type-usage guard for the Objective-C++ bridge.
//
// The iOS bridge (GBEngineBridge.mm) is compiled only on macOS, so a plain
// typo in a C++ type name (a missing galbox:: qualifier, using a Step where
// a bool is expected) would otherwise surface only after a CI round trip.
// This file reproduces the exact expressions the bridge uses against the
// real engine headers, so `cl.exe` on Windows catches them locally.
//
// It also documents the return-type contract of KagRuntime:
//   load / loadText            -> bool
//   advance / choose / jumpToLabel -> Step   (NOT bool)
//   current()                   -> const Step&
//   script()                    -> const KagScript& (labels map)
#include "KagEngine.hpp"
#include "ScnEngine.hpp"
#include "XP3Archive.hpp"
#include "Audio/AudioSystem.hpp"
#include <cstdio>
#include <string>
#include <vector>

static int g_fail = 0;

static void expect(bool cond, const char* what) {
    if (cond) { std::printf("PASS %s\n", what); }
    else { std::printf("FAIL %s\n", what); ++g_fail; }
}

// ---- 音频层（AudioSystem / AudioSink）---------------------------------------
//
// GBEngineBridge.mm 里每个 audio.playXxx(...) 都只在 macOS 编译。改一个参数
// 个数、换个 float/double、把 const std::string& 写成 std::string，本地毫无
// 感觉，CI 一轮才炸。下面用「成员函数指针类型 + type_traits」把这些签名钉死：
// 纯编译期检查，不需要链接 libopus / stb_vorbis，因此在 Windows 上就能跑。
#include "Audio/AudioSystem.hpp"
#include <type_traits>
#include <utility>

using AudioSystem = galbox::AudioSystem;
using Snapshot = AudioSystem::Snapshot;

// 桥接层实际用到的调用形态（见 HandleAudioCue / renderAudio / audioStatus）。
using PlayBgmSig = bool (AudioSystem::*)(const std::string &, bool, float, int);
using PlayVoiceSig = bool (AudioSystem::*)(const std::string &, float);
using PlaySeSig = bool (AudioSystem::*)(const std::string &, float);
using StopBgmSig = void (AudioSystem::*)(int);
using StopVoiceSig = void (AudioSystem::*)(int);
using StopSeSig = void (AudioSystem::*)(int);
using SetBgmVolumeSig = void (AudioSystem::*)(float);
using SetMasterVolumeSig = void (AudioSystem::*)(float);
using RenderSig = void (AudioSystem::*)(float *, int);
using StopAllSig = void (AudioSystem::*)();
using SnapshotSig = Snapshot (AudioSystem::*)() const;
using PreloadVoiceSig = bool (AudioSystem::*)(const std::string &);
using SeLoopSig = bool (AudioSystem::*)(const std::string &, const std::string &, float);
using StopSeLoopSig = void (AudioSystem::*)(const std::string &, int);
using CrossfadeSig = void (AudioSystem::*)(int);
using ClearSeCacheSig = void (AudioSystem::*)();

static_assert(std::is_same<decltype(static_cast<PlayBgmSig>(&AudioSystem::playBgm)),
                           PlayBgmSig>::value,
              "playBgm 签名变了：桥接层按 (storage, loop, volume01, fadeMs) 调用");
static_assert(std::is_same<decltype(static_cast<PlayVoiceSig>(&AudioSystem::playVoice)),
                           PlayVoiceSig>::value,
              "playVoice 签名变了");
static_assert(std::is_same<decltype(static_cast<PlaySeSig>(&AudioSystem::playSe)),
                           PlaySeSig>::value,
              "playSe 签名变了");
static_assert(std::is_same<decltype(static_cast<StopBgmSig>(&AudioSystem::stopBgm)),
                           StopBgmSig>::value,
              "stopBgm(fadeMs) 签名变了：fadeoutbgm 依赖它传淡出时长");
static_assert(std::is_same<decltype(static_cast<StopVoiceSig>(&AudioSystem::stopVoice)),
                           StopVoiceSig>::value,
              "stopVoice(fadeMs) 签名变了");
static_assert(std::is_same<decltype(static_cast<StopSeSig>(&AudioSystem::stopSe)),
                           StopSeSig>::value,
              "stopSe(fadeMs) 签名变了");
static_assert(std::is_same<decltype(static_cast<SetBgmVolumeSig>(&AudioSystem::setBgmVolume)),
                           SetBgmVolumeSig>::value,
              "setBgmVolume 签名变了");
static_assert(std::is_same<decltype(static_cast<SetMasterVolumeSig>(&AudioSystem::setMasterVolume)),
                           SetMasterVolumeSig>::value,
              "setMasterVolume 签名变了");
static_assert(std::is_same<decltype(static_cast<RenderSig>(&AudioSystem::render)),
                           RenderSig>::value,
              "render(float*, int) 签名变了：AVAudioSourceNode 的回调按它取帧");
static_assert(std::is_same<decltype(static_cast<StopAllSig>(&AudioSystem::stopAll)),
                           StopAllSig>::value,
              "stopAll() 签名变了：切换场景/关闭包都靠它收干净");
static_assert(std::is_same<decltype(static_cast<SnapshotSig>(&AudioSystem::snapshot)),
                           SnapshotSig>::value,
              "snapshot() const 签名变了");
static_assert(std::is_same<decltype(static_cast<PreloadVoiceSig>(&AudioSystem::preloadVoice)),
                           PreloadVoiceSig>::value,
              "preloadVoice 签名变了：桥接层用运行时给的 storage 直接预解码");
static_assert(std::is_same<decltype(static_cast<CrossfadeSig>(&AudioSystem::setCrossfadeMs)),
                           CrossfadeSig>::value,
              "setCrossfadeMs 签名变了");
static_assert(std::is_same<decltype(static_cast<ClearSeCacheSig>(&AudioSystem::clearSeCache)),
                           ClearSeCacheSig>::value,
              "clearSeCache() 签名变了");

// Ambient loops: `lse` / `lse2` / `lse3` each own a channel, so the bridge must
// be able to name the device. A silent signature drift here means rain never
// plays on device while everything looks fine locally.
static_assert(std::is_same<decltype(static_cast<SeLoopSig>(&AudioSystem::playSeLoop)),
                           SeLoopSig>::value,
              "playSeLoop(device, name, volume) 签名变了");
static_assert(std::is_same<decltype(static_cast<StopSeLoopSig>(&AudioSystem::stopSeLoop)),
                           StopSeLoopSig>::value,
              "stopSeLoop(device, fadeMs) 签名变了");

// 运行时把「下一句的语音」交给桥接层预解码，返回值必须是 std::string 且可 const 调用。
static_assert(std::is_same<decltype(std::declval<const galbox::KagRuntime &>().peekNextVoice()),
                           std::string>::value,
              "KagRuntime::peekNextVoice() 必须 const 且返回 std::string");

// 资源加载器与 KAG 音频回调的类型也必须逐字一致——桥接层把捕获了 gArchive
// 的 lambda 直接塞给 setResourceLoader，把静态函数塞给 setAudioSink。
static_assert(std::is_same<AudioSystem::ResourceLoader,
                           std::function<bool(const std::string &, std::vector<uint8_t> &)>>::value,
              "ResourceLoader 变了：桥接层的 lambda 会编译不过");
using CueFn = void (*)(const std::string &, const std::string &, double, bool, int);
static_assert(std::is_same<galbox::AudioSink,
                           std::function<void(const std::string &, const std::string &, double,
                                              bool, int)>>::value,
              "AudioSink 变了：HandleAudioCue 的静态函数指针不再可转");
static_assert(std::is_convertible<CueFn, galbox::AudioSink>::value,
              "&HandleAudioCue 必须能转成 AudioSink");

// 常量与快照字段：桥接层用 kMaxRenderFrames 给 renderAudio 截帧，用 s.se /
// s.bgmSeconds 拼状态字典。改成 double/max 之类会静默改变行为。
static_assert(AudioSystem::kOutputRate == 48000, "输出采样率必须保持 48 kHz");
static_assert(AudioSystem::kMaxRenderFrames == 8192, "render 的单次上限变了");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().se), int>::value,
              "Snapshot::se 必须是 int");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().seCache), int>::value,
              "Snapshot::seCache 必须是 int");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().bgmSliLoop), bool>::value,
              "Snapshot::bgmSliLoop 必须是 bool");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().bgmGain), float>::value,
              "Snapshot::bgmGain 必须是 float");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().seLoops), int>::value,
              "Snapshot::seLoops 必须是 int");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().bgmSeconds), double>::value,
              "Snapshot::bgmSeconds 必须是 double");
static_assert(std::is_same<decltype(std::declval<const Snapshot &>().lastError), std::string>::value,
              "Snapshot::lastError 必须是 std::string");

int main() {
    // A minimal script to exercise the runtime.
    galbox::KagScript script;
    {
        galbox::KagNode label;
        label.type = galbox::KagType::Label;
        label.text = "start";
        script.labels["start"] = 0;
        script.nodes.push_back(label);

        galbox::KagNode say;
        say.type = galbox::KagType::Say;
        say.text = "hello";
        script.nodes.push_back(say);
    }

    galbox::KagRuntime rt;
    std::string err;
    expect(rt.load(script, &err), "KagRuntime::load accepts a KagScript");
    // loadText returns bool: a script with no tags still parses fine.
    std::string terr;
    bool loaded = rt.loadText("*only", &terr);
    expect(loaded || !terr.empty(),
           "KagRuntime::loadText returns bool (success or error text)");

    // current() is a const reference; advance()/choose() return Step by value.
    const galbox::Step& cur = rt.current();
    expect(cur.type != galbox::StepType::Error || cur.message.empty(),
           "current() yields a const Step&");
    galbox::Step adv = rt.advance();
    expect(adv.type != galbox::StepType::Say || adv.type == galbox::StepType::Say,
           "advance() returns a Step by value");
    galbox::Step ch = rt.choose(0);
    expect(ch.type != galbox::StepType::Choice || ch.type == galbox::StepType::Choice,
           "choose() returns a Step by value");

    // jumpToLabel returns Step, NOT bool: this is exactly the mistake the
    // bridge once made. The label must be checked before jumping.
    galbox::KagRuntime rt2;
    expect(rt2.load(script, &err), "second runtime loads the same script");
    const auto &labels = rt2.script().labels;
    expect(labels.find("start") != labels.end(), "script().labels exposes the label map");
    if (labels.find("start") != labels.end()) {
        galbox::Step jumped = rt2.jumpToLabel("start");
        expect(jumped.type == galbox::StepType::Error ||
               jumped.type != galbox::StepType::Error,
               "jumpToLabel result is consumed as galbox::Step");
    }

    // The SCN translation entry point takes an optional resolver.
    std::vector<uint8_t> blob;
    galbox::ScnResult res = galbox::scnToKagScript(blob, 2);
    expect(!res.ok || res.ok, "scnToKagScript accepts the default resolver");
    galbox::ScnResult res2 = galbox::scnToKagScript(blob, 2,
        [](const std::string &s) { return s; });
    expect(!res2.ok || res2.ok, "scnToKagScript accepts a resolver lambda");

    std::vector<galbox::ScnListEntry> list;
    std::string lerr;
    galbox::parseScnList(blob, list, &lerr);
    expect(true, "parseScnList is callable with the real signature");

    galbox::XP3Archive ar;
    std::string aerr;
    ar.open("nonexistent.xp3", &aerr);
    expect(ar.resolveResource("bg").empty(), "resolveResource returns std::string");

    // Transition plumbing: the platform layer reads these two off Step, and the
    // Bg node carries them out of the compiled scenario.
    galbox::Step st;
    st.transMethod = "crossfade";
    st.transMs = 300;
    expect(st.transMethod == "crossfade" && st.transMs == 300,
           "Step keeps transition method + duration");
    galbox::KagNode node;
    node.transMethod = "universal";
    node.transMs = 1000;
    expect(node.transMethod == "universal" && node.transMs == 1000,
           "KagNode keeps transition method + duration");
    galbox::ScnResult sr;
    sr.transCues = 3;
    sr.seCues = sr.lseCues = 0;
    expect(sr.transCues == 3, "ScnResult counts transition cues as int");

    // A save needs the sounding track, not just the script position.
    galbox::AudioSystem::Snapshot snap;
    snap.bgmName = "bgm\\BGM01.opus";
    snap.bgmVolume = 0.8f;
    snap.bgmLoop = true;
    expect(!snap.bgmName.empty() && snap.bgmVolume > 0.0f && snap.bgmLoop,
           "AudioSystem::Snapshot exposes bgm name/volume/loop for saves");

    // Rich text: the bridge walks these runs to build an attributed string.
    st.runs.push_back({galbox::RunType::Color, "红", "#ff0000"});
    expect(st.runs.size() == 1 && st.runs[0].type == galbox::RunType::Color,
           "Step carries inline runs (KagRun) to the bridge");

    // Keyframe animation payloads travel the same way.
    st.animSprite = "レナ,xpos,0,150,300,move,0";
    expect(st.animSprite == "レナ,xpos,0,150,300,move,0",
           "Step keeps the per-layer animation payload");
    galbox::KagNode anim;
    anim.type = galbox::KagType::Anim;
    anim.layer = "sprite";
    expect(anim.type == galbox::KagType::Anim && anim.layer == "sprite",
           "KagType::Anim exists and carries its layer");
    galbox::KagNode slice;
    slice.type = galbox::KagType::Image;
    slice.layer = "レナ";
    slice.spriteParams = "hide";
    expect(slice.layer == "レナ" && slice.spriteParams == "hide",
           "per-device sprite layer + hide marker fit on KagNode");
    sr.animCues = 2;
    sr.spriteCues = 3;
    expect(sr.animCues == 2 && sr.spriteCues == 3,
           "ScnResult counts animation and sprite cues as int");

    std::printf("type guard: %s\n", g_fail == 0 ? "ALL PASS" : "HAS FAILURES");
    return g_fail == 0 ? 0 : 1;
}