// GalBox Native Engine - Ogg Vorbis track (voice / sound effects)
//
// Every voice line and sound effect in the game is Ogg Vorbis: voice is
// 48 kHz mono (`voice\<id>.ogg`, 25 580 files), sound effects are 44.1 kHz
// mono or stereo (`sound\*.ogg`, 384 files). Apple ships no Vorbis decoder at
// all, so this uses the vendored stb_vorbis.
//
// Voice lines are a few seconds long, so the whole file is decoded once into
// a float buffer; playback (and the 44.1 -> 48 kHz conversion sound effects
// need) then costs nothing per sample.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "AudioSource.hpp"

struct stb_vorbis;

namespace galbox {

class VorbisTrack : public AudioSource {
public:
    VorbisTrack() = default;
    ~VorbisTrack() override;

    bool open(const uint8_t* data, size_t size, std::string* err);
    // Copies the decoded, already-48 kHz audio out as interleaved stereo.
    // Used to seed the sound-effect clip cache, so a repeated [playse] never
    // decodes the file (or resamples it) a second time.
    void copyStereo(std::vector<float>* out) const;

    int read(float* out, int frames) override;
    void rewind() override;
    int64_t totalFrames() const override { return outFrames_; }
    int channels() const override { return 2; }

    int sourceChannels() const { return srcChannels_; }
    int sourceRate() const { return srcRate_; }
    int64_t sourceFrames() const { return srcFrames_; }

private:
    std::string err_;
    int srcChannels_ = 0;
    int srcRate_ = 0;
    int64_t srcFrames_ = 0;
    int64_t outFrames_ = 0;    // at 48 kHz after the one-time resample
    int64_t pos_ = 0;          // frames already played
    std::vector<float> pcm_;   // interleaved, 48 kHz, srcChannels_ wide
};

}  // namespace galbox
