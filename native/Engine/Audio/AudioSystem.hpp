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
#include <cstddef>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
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

    // Decodes a voice line now and keeps it for the next playVoice() call. The
    // bridge calls this right after a line is shown, while the previous voice
    // is still playing: a tap then costs nothing instead of ~7 ms of Vorbis
    // decode on the main thread. Only the newest line is kept (voice files are
    // unique per line, so a cache would only ever hold one useful entry).
    bool preloadVoice(const std::string& name);
    void clearVoiceCache();

    // Cross-fade applied when playBgm swaps to a different track with fadeMs
    // == 0. Without it the cut between two tracks is a hard step in the
    // waveform, which is the "click" heard when a scene changes music.
    void setCrossfadeMs(int ms);
    int crossfadeMs() const;

    bool playSe(const std::string& name, float volume);
    void stopSe(int fadeMs = 0);

    // Ambient / looping sound effects. KAG's `lse`, `lse2`, `lse3` are separate
    // devices (rain, wind, cicadas ...) that keep playing until the game clears
    // them, so each device owns one channel instead of sharing the one-shot
    // SE pool. Re-requesting the same file on the same device is a no-op: the
    // compiled scenario repeats the whole environment snapshot on every line.
    bool playSeLoop(const std::string& device, const std::string& name, float volume);
    void stopSeLoop(const std::string& device, int fadeMs = 0);
    void stopAllSeLoops(int fadeMs = 0);

    // Sound effects are short, finite and repeat constantly (footsteps, page
    // turns, slaps). Decoding one costs ~23 ms on a desktop CPU — and several
    // times that on a phone — so [playse] used to stall the main thread every
    // single time. Decoded 48 kHz stereo PCM of recently played effects is
    // therefore kept here, keyed by archive path, capped by bytes and evicted
    // least-recently-used first.
    void clearSeCache();
    int seCacheClips() const;
    size_t seCacheBytes() const;
    static constexpr size_t kSeCacheBudgetBytes = 24u * 1024u * 1024u;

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
        int seLoops = 0;             // ambient loops (`lse`/`lse2`/`lse3`) sounding
        std::string seLoopNames;     // "lse=sound\\雨.ogg,lse2=..."
        int seCache = 0;             // decoded sound effects held in memory
        bool bgmSliLoop = false;     // `.sli` intro/loop region is in use
        bool bgmCrossfade = false;   // an outgoing track is still fading out
        float bgmGain = 0.0f;        // current gain of the new track during a fade
        float bgmPrevGain = 0.0f;    // gain of the outgoing track during a fade
        double bgmLoopFrom = 0.0;    // seconds
        double bgmLoopTo = 0.0;
        int64_t bgmSeams = 0;        // jumps back to the loop start so far
        std::string bgmName;
        float bgmVolume = 0.0f;      // gain the scenario asked for (0..1)
        bool bgmLoop = false;        // BGM is looping — needed to resume a save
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
        uint64_t startedAt = 0;   // used to steal the oldest sound effect slot
    };

    struct SeClip {
        std::shared_ptr<const std::vector<float>> pcm;  // 48 kHz interleaved stereo
        std::list<std::string>::iterator order;
        size_t bytes = 0;
    };

    void startFadeOut(Channel& ch, int fadeMs);
    void applySliLoop(const std::string& name, class OpusTrack* track);
    int mixChannel(Channel& ch, float* out, int frames, float* scratch);
    void tickFade(Channel& ch, int frames);
    Channel* takeSeSlot();
    void putSeClip(const std::string& name, std::shared_ptr<const std::vector<float>> pcm);
    void dropOldestSeClip();
    void clearSeCacheLocked();

    mutable std::mutex mutex_;
    ResourceLoader loader_;
    Channel bgm_;
    Channel bgmPrev_;          // outgoing track during a cross-fade
    Channel voice_;
    std::vector<Channel> se_;
    std::unordered_map<std::string, Channel> seLoops_;  // device name -> channel
    std::unordered_map<std::string, SeClip> seClips_;
    std::list<std::string> seOrder_;
    size_t seClipBytes_ = 0;
    // Decoded next voice line, kept until it is played (or replaced).
    std::string voicePreName_;
    std::shared_ptr<const std::vector<float>> voicePrePcm_;
    int crossfadeMs_ = 250;
    uint64_t nextStart_ = 0;
    float master_ = 1.0f;
    std::string err_;
    std::vector<float> scratch_;   // per-channel render buffer
};

}  // namespace galbox
