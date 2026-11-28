#include "AudioSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "OpusTrack.hpp"
#include "VorbisTrack.hpp"

namespace galbox {

namespace {
constexpr int kSeSlots = 4;

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
}  // namespace

// CI（以及真机 Console）用这个标记确认音频层真的进了二进制。
// 不要写成「const char + volatile 读一下」：常量会被编译器折叠，符号随后被
// -dead_strip 丢掉，CI 就会误报「没链接」。这里导出一个外部 C 符号，由桥接层
// 在打开游戏包时真的打进设备日志，字符串因此必然存在。
extern "C" const char* galbox_audio_build_tag(void) {
    return "GBAUDIO_V1_LIBOPUS_STB";
}

AudioSystem::AudioSystem() { se_.resize(kSeSlots); }

AudioSystem& AudioSystem::instance() {
    static AudioSystem sys;
    return sys;
}

void AudioSystem::setResourceLoader(ResourceLoader fn) {
    std::lock_guard<std::mutex> lock(mutex_);
    loader_ = std::move(fn);
}

void AudioSystem::startFadeOut(Channel& ch, int fadeMs) {
    if (!ch.active) return;
    if (fadeMs <= 0) {
        ch.gain = 0.0f;
        ch.target = 0.0f;
        ch.active = false;
        ch.source.reset();
        ch.bytes.reset();
        return;
    }
    ch.target = 0.0f;
    ch.fadingOut = true;
    ch.perFrame = ch.gain / (float)((int64_t)fadeMs * kOutputRate / 1000);
}

bool AudioSystem::playBgm(const std::string& name, bool loop, float volume, int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    err_.clear();
    // ScnEngine emits a playbgm cue on every line whose env snapshot still
    // carries the track; restarting the file each line would stutter, so an
    // identical track that is already running is left alone.
    if (bgm_.active && bgm_.name == name) {
        bgm_.looping = loop;
        bgm_.target = clamp01(volume);
        return true;
    }
    std::unique_ptr<AudioSource> src;
    std::unique_ptr<std::vector<uint8_t>> bytes(new std::vector<uint8_t>());
    if (!loader_) { err_ = "没有设置资源加载器"; return false; }
    if (!loader_(name, *bytes)) { err_ = "读不到音频资源: " + name; return false; }
    if (bytes->size() < 4 || std::memcmp(bytes->data(), "OggS", 4) != 0) {
        err_ = "不是 Ogg 音频资源: " + name;
        return false;
    }
    OggReader probe;
    std::string probeErr;
    if (!probe.parse(bytes->data(), bytes->size(), &probeErr)) {
        err_ = probeErr;
        return false;
    }
    if (probe.opusHead().valid) {
        auto opus = std::unique_ptr<OpusTrack>(new OpusTrack());
        if (!opus->open(bytes->data(), bytes->size(), &err_)) return false;
        opus->setLoop(loop);
        src = std::move(opus);
    } else {
        auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
        if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;
        src = std::move(vorbis);
    }
    // Retire the old track (jump cut unless a fade was requested).
    bgm_.source = std::move(src);
    bgm_.bytes = std::move(bytes);
    bgm_.name = name;
    bgm_.looping = loop;
    bgm_.active = true;
    bgm_.fadingOut = false;
    bgm_.perFrame = 0.0f;
    bgm_.gain = (fadeMs > 0) ? 0.0f : clamp01(volume);
    bgm_.target = clamp01(volume);
    if (fadeMs > 0)
        bgm_.perFrame = bgm_.target / (float)((int64_t)fadeMs * kOutputRate / 1000);
    return true;
}

void AudioSystem::stopBgm(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    startFadeOut(bgm_, fadeMs);
    if (!bgm_.active) bgm_.name.clear();
}

void AudioSystem::setBgmVolume(float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!bgm_.active) return;
    bgm_.target = clamp01(volume);
    bgm_.perFrame = 0.0f;
}

bool AudioSystem::playVoice(const std::string& name, float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    err_.clear();
    if (name.empty()) return false;
    auto bytes = std::unique_ptr<std::vector<uint8_t>>(new std::vector<uint8_t>());
    if (!loader_) { err_ = "没有设置资源加载器"; return false; }
    if (!loader_(name, *bytes)) { err_ = "读不到语音资源: " + name; return false; }
    if (bytes->size() < 4 || std::memcmp(bytes->data(), "OggS", 4) != 0) {
        err_ = "不是 Ogg 语音资源: " + name;
        return false;
    }
    auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
    if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;
    vorbis->rewind();
    voice_.source = std::move(vorbis);
    voice_.bytes = std::move(bytes);
    voice_.name = name;
    voice_.looping = false;
    voice_.active = true;
    voice_.fadingOut = false;
    voice_.perFrame = 0.0f;
    voice_.gain = clamp01(volume);
    voice_.target = clamp01(volume);
    return true;
}

void AudioSystem::stopVoice(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    startFadeOut(voice_, fadeMs);
    if (!voice_.active) voice_.name.clear();
}

bool AudioSystem::playSe(const std::string& name, float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    err_.clear();
    auto bytes = std::unique_ptr<std::vector<uint8_t>>(new std::vector<uint8_t>());
    if (!loader_) { err_ = "没有设置资源加载器"; return false; }
    if (!loader_(name, *bytes)) { err_ = "读不到音效资源: " + name; return false; }
    if (bytes->size() < 4 || std::memcmp(bytes->data(), "OggS", 4) != 0) {
        err_ = "不是 Ogg 音效资源: " + name;
        return false;
    }
    auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
    if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;
    // Prefer a free slot; otherwise steal the oldest one.
    Channel* slot = nullptr;
    for (auto& c : se_) {
        if (!c.active) { slot = &c; break; }
    }
    if (!slot) {
        slot = &se_.front();
    }
    slot->source = std::move(vorbis);
    slot->bytes = std::move(bytes);
    slot->name = name;
    slot->looping = false;
    slot->active = true;
    slot->fadingOut = false;
    slot->perFrame = 0.0f;
    slot->gain = clamp01(volume);
    slot->target = clamp01(volume);
    return true;
}

void AudioSystem::stopSe(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& c : se_) startFadeOut(c, fadeMs);
}

void AudioSystem::stopAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto* ch : {&bgm_, &voice_}) {
        ch->gain = ch->target = 0.0f;
        ch->active = false;
        ch->source.reset();
        ch->bytes.reset();
    }
    for (auto& c : se_) {
        c.gain = c.target = 0.0f;
        c.active = false;
        c.source.reset();
        c.bytes.reset();
    }
}

void AudioSystem::setMasterVolume(float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    master_ = clamp01(volume);
}

float AudioSystem::masterVolume() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return master_;
}

// Ramp the channel gain toward its target across this buffer.
void AudioSystem::tickFade(Channel& ch, int frames) {
    if (!ch.active) return;
    if (ch.gain == ch.target) {
        if (ch.fadingOut && ch.target == 0.0f) {
            ch.active = false;
            ch.source.reset();
            ch.bytes.reset();
        }
        return;
    }
    const float delta = ch.perFrame > 0.0f ? ch.perFrame * (float)frames
                                           : (ch.target - ch.gain);
    const float step = std::fabs(delta);
    if (ch.target > ch.gain) {
        ch.gain = std::min(ch.target, ch.gain + step);
    } else {
        ch.gain = std::max(ch.target, ch.gain - step);
    }
    if (ch.gain == ch.target && ch.fadingOut && ch.target == 0.0f) {
        ch.active = false;
        ch.source.reset();
        ch.bytes.reset();
    }
}

int AudioSystem::mixChannel(Channel& ch, float* out, int frames, float* scratch) {
    if (!ch.active || !ch.source) return 0;
    const int got = ch.source->read(scratch, frames);
    if (got <= 0) {
        if (ch.looping) {
            ch.source->rewind();
            const int again = ch.source->read(scratch, frames);
            if (again <= 0) {
                ch.active = false;
                ch.source.reset();
                return 0;
            }
            for (int i = 0; i < again * 2; ++i) out[i] += scratch[i] * ch.gain * master_;
            return again;
        }
        ch.active = false;
        ch.source.reset();
        return 0;
    }
    for (int i = 0; i < got * 2; ++i) out[i] += scratch[i] * ch.gain * master_;
    return got;
}

void AudioSystem::render(float* out, int frames) {
    if (!out || frames <= 0) return;
    if (frames > kMaxRenderFrames) frames = kMaxRenderFrames;
    std::lock_guard<std::mutex> lock(mutex_);
    std::memset(out, 0, (size_t)frames * 2 * sizeof(float));
    const size_t need = (size_t)frames * 2;
    if (scratch_.size() < need) scratch_.resize(need);
    float* scratch = scratch_.data();

    mixChannel(bgm_, out, frames, scratch);
    tickFade(bgm_, frames);
    mixChannel(voice_, out, frames, scratch);
    tickFade(voice_, frames);
    for (auto& c : se_) {
        mixChannel(c, out, frames, scratch);
        tickFade(c, frames);
    }
    // Hard clip: a stack of full-volume channels must never produce garbage
    // that the platform mixer would have to deal with.
    for (int i = 0; i < frames * 2; ++i) {
        if (out[i] > 1.0f) out[i] = 1.0f;
        else if (out[i] < -1.0f) out[i] = -1.0f;
    }
}

AudioSystem::Snapshot AudioSystem::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Snapshot s;
    s.bgm = bgm_.active;
    s.voice = voice_.active;
    s.bgmName = bgm_.name;
    s.voiceName = voice_.name;
    for (const auto& c : se_) if (c.active) ++s.se;
    if (auto* opus = dynamic_cast<OpusTrack*>(bgm_.source.get())) {
        s.bgmSeconds = (double)opus->decodedSamples() / (double)kOutputRate;
        s.bgmLength = (double)opus->totalFrames() / (double)kOutputRate;
    } else if (auto* vorbis = dynamic_cast<VorbisTrack*>(bgm_.source.get())) {
        s.bgmLength = (double)vorbis->totalFrames() / (double)kOutputRate;
    }
    s.lastError = err_;
    return s;
}

}  // namespace galbox
