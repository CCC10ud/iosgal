#include "AudioSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "OpusTrack.hpp"
#include "SliLoop.hpp"
#include "VorbisTrack.hpp"

namespace galbox {

namespace {
constexpr int kSeSlots = 4;

float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// A sound effect played from the clip cache: pure memcpy, no decoder work and
// no per-sample gain maths beyond the channel ramp.
class PcmClip : public AudioSource {
public:
    explicit PcmClip(std::shared_ptr<const std::vector<float>> pcm) : pcm_(std::move(pcm)) {}

    int read(float* out, int frames) override {
        if (!out || frames <= 0) return 0;
        const int64_t total = (int64_t)(pcm_->size() / 2);
        const int64_t left = total - pos_;
        if (left <= 0) return 0;
        const int n = frames < left ? frames : (int)left;
        std::memcpy(out, pcm_->data() + (size_t)pos_ * 2, (size_t)n * 2 * sizeof(float));
        pos_ += n;
        return n;
    }
    void rewind() override { pos_ = 0; }
    int64_t totalFrames() const override { return (int64_t)(pcm_->size() / 2); }
    int channels() const override { return 2; }

private:
    std::shared_ptr<const std::vector<float>> pcm_;
    int64_t pos_ = 0;
};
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
    // A different loader means a different package: cached clips belong to the
    // old archive and must not be served for the new one.
    clearSeCacheLocked();
    // Same for ambient loops: the rain of the previous game must not keep
    // falling into the next one.
    for (auto& kv : seLoops_) {
        kv.second.target = kv.second.gain = 0.0f;
        kv.second.active = false;
        kv.second.source.reset();
        kv.second.bytes.reset();
    }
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

void AudioSystem::applySliLoop(const std::string& name, OpusTrack* track) {
    if (!track || !loader_) return;
    std::vector<uint8_t> sli;
    if (!loader_(name + ".sli", sli)) return;  // most tracks have none
    SliLoop link;
    if (!parseSliLoop(sli.data(), sli.size(), &link)) return;
    std::string lerr;
    // `.sli` spells the jump point From and the landing point To, i.e.
    // From > To; setLoopRange takes (landing, jump).
    if (!track->setLoopRange(link.to, link.from, &lerr)) {
        if (err_.empty()) err_ = "sli 循环点被忽略: " + lerr;
    }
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
        // Kirikiri ships a sibling `.sli` next to every looping track: it
        // marks where the intro ends and the loopable middle begins. Without
        // it a looping BGM repeats its intro every cycle and never reaches the
        // outro — audible on the very first track of the game.
        if (loop) applySliLoop(name, opus.get());
        src = std::move(opus);
    } else {
        auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
        if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;
        src = std::move(vorbis);
    }
    // Retire the old track. A hard swap is a step in the waveform — audible as
    // a click right at the moment the scene changes music — so the outgoing
    // track keeps playing for a short cross-fade while the new one ramps up.
    const int xfade = fadeMs > 0 ? fadeMs : crossfadeMs_;
    if (bgm_.active) {
        if (bgmPrev_.active) {  // a third track arrives mid-fade: drop the oldest
            bgmPrev_.source.reset();
            bgmPrev_.bytes.reset();
            bgmPrev_.active = false;
        }
        if (xfade > 0) {
            bgmPrev_ = std::move(bgm_);
            bgm_.source.reset();
            bgm_.bytes.reset();
            bgm_.name.clear();
            bgm_.active = false;
            bgm_.gain = bgm_.target = 0.0f;
            bgm_.perFrame = 0.0f;
            bgm_.fadingOut = false;
            startFadeOut(bgmPrev_, xfade);
        }
    }
    bgm_.source = std::move(src);
    bgm_.bytes = std::move(bytes);
    bgm_.name = name;
    bgm_.looping = loop;
    bgm_.active = true;
    bgm_.fadingOut = false;
    bgm_.perFrame = 0.0f;
    bgm_.gain = (xfade > 0) ? 0.0f : clamp01(volume);
    bgm_.target = clamp01(volume);
    if (xfade > 0)
        bgm_.perFrame = bgm_.target / (float)((int64_t)xfade * kOutputRate / 1000);
    return true;
}

void AudioSystem::setCrossfadeMs(int ms) {
    std::lock_guard<std::mutex> lock(mutex_);
    crossfadeMs_ = ms < 0 ? 0 : (ms > 5000 ? 5000 : ms);
}

int AudioSystem::crossfadeMs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return crossfadeMs_;
}

void AudioSystem::stopBgm(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    startFadeOut(bgm_, fadeMs);
    if (!bgm_.active) bgm_.name.clear();
    // The previous track may still be cross-fading: silence it too, otherwise
    // "stop BGM" would leave the old song playing for another quarter second.
    if (bgmPrev_.active) startFadeOut(bgmPrev_, fadeMs);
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

    // Pre-decoded line (bridge prefetches the next one after each advance):
    // playing it costs a memcpy instead of a Vorbis decode on the main thread.
    if (voicePrePcm_ && voicePreName_ == name) {
        Channel& ch = voice_;
        ch.source.reset(new PcmClip(voicePrePcm_));
        ch.bytes.reset();
        ch.name = name;
        ch.looping = false;
        ch.active = true;
        ch.fadingOut = false;
        ch.perFrame = 0.0f;
        ch.gain = clamp01(volume);
        ch.target = clamp01(volume);
        return true;
    }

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

bool AudioSystem::preloadVoice(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (name.empty()) return false;
    if (voicePrePcm_ && voicePreName_ == name) return true;  // already decoded
    if (!loader_) return false;
    std::vector<uint8_t> bytes;
    if (!loader_(name, bytes)) return false;
    if (bytes.size() < 4 || std::memcmp(bytes.data(), "OggS", 4) != 0) return false;
    VorbisTrack track;
    std::string derr;
    if (!track.open(bytes.data(), bytes.size(), &derr)) return false;
    std::shared_ptr<std::vector<float>> pcm(new std::vector<float>());
    track.copyStereo(pcm.get());
    voicePrePcm_ = pcm;
    voicePreName_ = name;
    return true;
}

void AudioSystem::clearVoiceCache() {
    std::lock_guard<std::mutex> lock(mutex_);
    voicePrePcm_.reset();
    voicePreName_.clear();
}

void AudioSystem::stopVoice(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    startFadeOut(voice_, fadeMs);
    if (!voice_.active) voice_.name.clear();
}

// Oldest-first slot stealing: the previous code always reused slot 0, which
// cut short whatever effect happened to sit there no matter how new it was.
AudioSystem::Channel* AudioSystem::takeSeSlot() {
    Channel* free = nullptr;
    Channel* oldest = nullptr;
    for (auto& c : se_) {
        if (!c.active) {
            if (!free) free = &c;
            continue;
        }
        if (!oldest || c.startedAt < oldest->startedAt) oldest = &c;
    }
    Channel* slot = free ? free : oldest;
    if (!slot) slot = &se_.front();
    slot->startedAt = ++nextStart_;
    return slot;
}

void AudioSystem::dropOldestSeClip() {
    if (seOrder_.empty()) return;
    const std::string victim = seOrder_.front();
    seOrder_.pop_front();
    auto it = seClips_.find(victim);
    if (it == seClips_.end()) return;
    seClipBytes_ -= it->second.bytes;
    seClips_.erase(it);
}

void AudioSystem::putSeClip(const std::string& name,
                            std::shared_ptr<const std::vector<float>> pcm) {
    if (!pcm) return;
    const size_t bytes = pcm->size() * sizeof(float);
    // One clip bigger than the whole budget: playing it is still fine, but
    // keeping it would evict everything else for a single effect.
    if (bytes == 0 || bytes > kSeCacheBudgetBytes) return;
    auto it = seClips_.find(name);
    if (it != seClips_.end()) {
        seClipBytes_ -= it->second.bytes;
        it->second.pcm = pcm;
        it->second.bytes = bytes;
        seOrder_.splice(seOrder_.end(), seOrder_, it->second.order);
    } else {
        seOrder_.push_back(name);
        SeClip clip;
        clip.pcm = std::move(pcm);
        clip.order = std::prev(seOrder_.end());
        clip.bytes = bytes;
        seClips_.emplace(name, std::move(clip));
    }
    seClipBytes_ += bytes;
    while (seClipBytes_ > kSeCacheBudgetBytes) dropOldestSeClip();
}

void AudioSystem::clearSeCacheLocked() {
    seClips_.clear();
    seOrder_.clear();
    seClipBytes_ = 0;
}

void AudioSystem::clearSeCache() {
    std::lock_guard<std::mutex> lock(mutex_);
    clearSeCacheLocked();
}

int AudioSystem::seCacheClips() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return (int)seClips_.size();
}

size_t AudioSystem::seCacheBytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return seClipBytes_;
}

bool AudioSystem::playSe(const std::string& name, float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    err_.clear();
    if (name.empty()) return false;

    // Cache hit: no archive read, no Vorbis decode, no 44.1 -> 48 kHz resample.
    // This is the whole point — [playse] fires on the main thread while a line
    // is being drawn, and the miss path measures ~23 ms on a desktop CPU.
    auto hit = seClips_.find(name);
    if (hit != seClips_.end()) {
        seOrder_.splice(seOrder_.end(), seOrder_, hit->second.order);
        Channel* slot = takeSeSlot();
        slot->source.reset(new PcmClip(hit->second.pcm));
        slot->bytes.reset();
        slot->name = name;
        slot->looping = false;
        slot->active = true;
        slot->fadingOut = false;
        slot->perFrame = 0.0f;
        slot->gain = clamp01(volume);
        slot->target = clamp01(volume);
        return true;
    }

    if (!loader_) { err_ = "没有设置资源加载器"; return false; }
    std::unique_ptr<std::vector<uint8_t>> bytes(new std::vector<uint8_t>());
    if (!loader_(name, *bytes)) { err_ = "读不到音效资源: " + name; return false; }
    if (bytes->size() < 4 || std::memcmp(bytes->data(), "OggS", 4) != 0) {
        err_ = "不是 Ogg 音效资源: " + name;
        return false;
    }
    OggReader probe;
    std::string probeErr;
    if (!probe.parse(bytes->data(), bytes->size(), &probeErr)) { err_ = probeErr; return false; }

    if (probe.opusHead().valid) {
        // Opus effects stream instead of being decoded up front; there is no
        // clip cache for them (an Opus "effect" can in principle be minutes
        // long, and keeping it as PCM would be pure waste).
        auto opus = std::unique_ptr<OpusTrack>(new OpusTrack());
        if (!opus->open(bytes->data(), bytes->size(), &err_)) return false;
        opus->setLoop(false);
        Channel* slot = takeSeSlot();
        slot->source = std::move(opus);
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

    auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
    if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;

    // Fill the cache with the decoded 48 kHz stereo PCM and play from it, so
    // the decoder and the 23 ms are paid exactly once per effect per package.
    std::shared_ptr<std::vector<float>> pcm(new std::vector<float>());
    vorbis->copyStereo(pcm.get());
    std::shared_ptr<const std::vector<float>> shared = pcm;
    putSeClip(name, shared);

    Channel* slot = takeSeSlot();
    slot->source.reset(new PcmClip(shared));
    slot->bytes.reset();  // the compressed file is no longer needed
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

bool AudioSystem::playSeLoop(const std::string& device, const std::string& name, float volume) {
    std::lock_guard<std::mutex> lock(mutex_);
    err_.clear();
    if (device.empty() || name.empty()) return false;

    auto& ch = seLoops_[device];
    if (ch.active && ch.name == name) {
        // Same track on the same device: the snapshot is just repeating itself.
        ch.target = clamp01(volume);
        ch.fadingOut = false;
        return true;
    }

    if (!loader_) { err_ = "没有设置资源加载器"; return false; }
    std::unique_ptr<std::vector<uint8_t>> bytes(new std::vector<uint8_t>());
    if (!loader_(name, *bytes)) { err_ = "读不到循环音效资源: " + name; return false; }
    if (bytes->size() < 4 || std::memcmp(bytes->data(), "OggS", 4) != 0) {
        err_ = "不是 Ogg 循环音效资源: " + name;
        return false;
    }
    OggReader probe;
    std::string probeErr;
    if (!probe.parse(bytes->data(), bytes->size(), &probeErr)) { err_ = probeErr; return false; }

    ch.source.reset();
    ch.bytes.reset();
    if (probe.opusHead().valid) {
        auto opus = std::unique_ptr<OpusTrack>(new OpusTrack());
        if (!opus->open(bytes->data(), bytes->size(), &err_)) return false;
        opus->setLoop(true);
        ch.source = std::move(opus);
        ch.bytes = std::move(bytes);
    } else {
        auto vorbis = std::unique_ptr<VorbisTrack>(new VorbisTrack());
        if (!vorbis->open(bytes->data(), bytes->size(), &err_)) return false;
        ch.source = std::move(vorbis);
        ch.bytes = std::move(bytes);
    }
    ch.name = name;
    ch.looping = true;
    ch.active = true;
    ch.fadingOut = false;
    ch.perFrame = 0.0f;
    ch.gain = clamp01(volume);
    ch.target = clamp01(volume);
    ch.startedAt = nextStart_++;
    return true;
}

void AudioSystem::stopSeLoop(const std::string& device, int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = seLoops_.find(device);
    if (it == seLoops_.end() || !it->second.active) return;
    startFadeOut(it->second, fadeMs);
}

void AudioSystem::stopAllSeLoops(int fadeMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& kv : seLoops_) startFadeOut(kv.second, fadeMs);
}

void AudioSystem::stopAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto* ch : {&bgm_, &bgmPrev_, &voice_}) {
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
    for (auto& kv : seLoops_) {
        kv.second.gain = kv.second.target = 0.0f;
        kv.second.active = false;
        kv.second.source.reset();
        kv.second.bytes.reset();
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

    mixChannel(bgmPrev_, out, frames, scratch);
    tickFade(bgmPrev_, frames);
    mixChannel(bgm_, out, frames, scratch);
    tickFade(bgm_, frames);
    mixChannel(voice_, out, frames, scratch);
    tickFade(voice_, frames);
    for (auto& c : se_) {
        mixChannel(c, out, frames, scratch);
        tickFade(c, frames);
    }
    for (auto& kv : seLoops_) {
        mixChannel(kv.second, out, frames, scratch);
        tickFade(kv.second, frames);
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
    s.seCache = (int)seClips_.size();
    s.bgmCrossfade = bgmPrev_.active;
    s.bgmGain = bgm_.gain;
    s.bgmPrevGain = bgmPrev_.gain;
    s.bgmName = bgm_.name;
    s.bgmVolume = (bgm_.target > 0.0f) ? bgm_.target : bgm_.gain;
    s.bgmLoop = bgm_.looping;
    s.voiceName = voice_.name;
    for (const auto& c : se_) if (c.active) ++s.se;
    for (const auto& kv : seLoops_) {
        if (!kv.second.active) continue;
        ++s.seLoops;
        if (!s.seLoopNames.empty()) s.seLoopNames += ",";
        s.seLoopNames += kv.first + "=" + kv.second.name;
    }
    if (auto* opus = dynamic_cast<OpusTrack*>(bgm_.source.get())) {
        s.bgmSeconds = (double)opus->decodedSamples() / (double)kOutputRate;
        s.bgmLength = (double)opus->totalFrames() / (double)kOutputRate;
        s.bgmSliLoop = opus->hasLoopRange();
        s.bgmLoopFrom = (double)opus->loopFrom() / (double)kOutputRate;
        s.bgmLoopTo = (double)opus->loopTo() / (double)kOutputRate;
        s.bgmSeams = opus->seams();
    } else if (auto* vorbis = dynamic_cast<VorbisTrack*>(bgm_.source.get())) {
        s.bgmLength = (double)vorbis->totalFrames() / (double)kOutputRate;
    }
    s.lastError = err_;
    return s;
}

}  // namespace galbox
