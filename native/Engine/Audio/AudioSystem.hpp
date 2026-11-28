// GalBox Native Engine - audio mixer
//
// Owns the three playback lanes a KAG game needs and renders them into one
// 48 kHz interleaved stereo stream:
//
//   BGM   - one looping track (bgm\BGMxx.opus, Opus)
//   Voice - one line at a time, interrupted by the next line (voice\*.ogg, Vorbis)
//   SE    - a small pool of overlapping sound effects (sound\*.ogg, Vorbis)
//
// The platform layer only has to call render() from its audio callback; all
// codec / container work stays inside the engine, which is what makes it
// verifiable on Windows against ffmpeg references instead of on device.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "AudioSource.hpp"

namespace galbox {

class AudioSystem {
public:
    // Fetches a resource by archive path (e.g. "bgm\\BGM01.opus").
    using ResourceLoader = std::function<bool(const std::string& name,
                                              std::vector<uint8_t>& out)>;

    static AudioSystem& instance();

    void setResourceLoader(ResourceLoader fn);

    // volume is 0.0 .. 1.0 (the game data stores 0 .. 100).
    bool playBgm(const std::string& name, bool loop, float volume, int fadeMs = 0);
    void stopBgm(int fadeMs = 0);
    void setBgmVolume(float volume);

    bool playVoice(const std::string& name, float volume);
    void stopVoice(int fadeMs = 0);

    bool playSe(const std::string& name, float volume);
    void stopSe(int fadeMs = 0);

    void stopAll();

    void setMasterVolume(float volume);
    float masterVolume() const;

    // Fill `frames` stereo frames (48 kHz). Called from the audio render thread.
    void render(float* out, int frames);

    // ---- introspection (tests, diagnostics UI) -----------------------------
    struct Snapshot {
        bool bgm = false;
        bool voice = false;
        int se = 0;
        std::string bgmName;
        std::string voiceName;
        double bgmSeconds = 0.0;
        double bgmLength = 0.0;
        std::string lastError;
    };
    Snapshot snapshot() const;
    const std::string& lastError() const { return err_; }

    static constexpr int kOutputRate = 48000;
    static constexpr int kMaxRenderFrames = 8192;

private:
    AudioSystem();

    struct Channel {
        std::unique_ptr<AudioSource> source;
        std::unique_ptr<std::vector<uint8_t>> bytes;  // keeps packet data alive
        std::string name;
        float gain = 0.0f;        // current gain
        float target = 0.0f;      // target gain (0 => fading out / stopped)
        float perFrame = 0.0f;    // linear ramp per frame, 0 => jump instantly
        bool looping = false;
        bool active = false;
        bool fadingOut = false;
    };

    void startFadeOut(Channel& ch, int fadeMs);
    int mixChannel(Channel& ch, float* out, int frames, float* scratch);
    void tickFade(Channel& ch, int frames);

    mutable std::mutex mutex_;
    ResourceLoader loader_;
    Channel bgm_;
    Channel voice_;
    std::vector<Channel> se_;
    float master_ = 1.0f;
    std::string err_;
    std::vector<float> scratch_;   // per-channel render buffer
};

}  // namespace galbox
