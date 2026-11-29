#include "VorbisTrack.hpp"

#include <cstring>

extern "C" {
#include "stb_vorbis_decl.h"
}

#include "AudioResampler.hpp"

namespace galbox {

namespace {
constexpr int kOutRate = 48000;
}  // namespace
VorbisTrack::~VorbisTrack() = default;

bool VorbisTrack::open(const uint8_t* data, size_t size, std::string* err) {
    pcm_.clear();
    pos_ = 0;
    srcFrames_ = 0;
    outFrames_ = 0;
    if (!data || size == 0) {
        if (err) *err = "空的 Vorbis 数据";
        return false;
    }
    int vErr = 0;
    stb_vorbis* v = stb_vorbis_open_memory(data, (int)size, &vErr, nullptr);
    if (!v) {
        if (err) *err = "stb_vorbis_open_memory 失败, error=" + std::to_string(vErr);
        return false;
    }
    stb_vorbis_info info = stb_vorbis_get_info(v);
    srcChannels_ = info.channels;
    srcRate_ = (int)info.sample_rate;
    if (srcChannels_ < 1 || srcChannels_ > 2 || srcRate_ <= 0) {
        stb_vorbis_close(v);
        if (err) *err = "不支持的 Vorbis 声道/采样率: " +
                        std::to_string(srcChannels_) + "ch " + std::to_string(srcRate_) + "Hz";
        return false;
    }

    // Decode the whole file: a voice line is ~5 s mono, the longest ambience
    // loop in the package is under a minute.
    std::vector<float> raw;
    int estimate = (int)stb_vorbis_stream_length_in_samples(v);
    if (estimate > 0) raw.reserve((size_t)estimate * srcChannels_ + 8192);
    int n = 0;
    int chans = 0;
    float** frame = nullptr;
    int64_t frames = 0;
    while ((n = stb_vorbis_get_frame_float(v, &chans, &frame)) > 0) {
        for (int i = 0; i < n; ++i)
            for (int c = 0; c < srcChannels_; ++c)
                raw.push_back(frame[c][i]);
        frames += n;
    }
    stb_vorbis_close(v);
    if (frames <= 0) {
        if (err) *err = "Vorbis 解出 0 个采样";
        return false;
    }
    srcFrames_ = frames;

    if (srcRate_ == kOutRate) {
        pcm_.swap(raw);
        outFrames_ = frames;
    } else {
        // 44.1 kHz sound effects: convert once, so playback is a plain copy.
        resampleBuffer(raw, srcRate_, kOutRate, srcChannels_, pcm_);
        outFrames_ = (int64_t)pcm_.size() / srcChannels_;
    }
    return true;
}

void VorbisTrack::rewind() { pos_ = 0; }

void VorbisTrack::copyStereo(std::vector<float>* out) const {
    if (!out) return;
    out->assign((size_t)outFrames_ * 2, 0.0f);
    if (outFrames_ <= 0) return;
    const float* src = pcm_.data();
    float* dst = out->data();
    if (srcChannels_ == 2) {
        std::memcpy(dst, src, (size_t)outFrames_ * 2 * sizeof(float));
    } else {
        for (int64_t i = 0; i < outFrames_; ++i) {
            dst[i * 2] = src[i];
            dst[i * 2 + 1] = src[i];
        }
    }
}

int VorbisTrack::read(float* out, int frames) {
    if (!out || frames <= 0 || outFrames_ <= 0) return 0;
    const int64_t left = outFrames_ - pos_;
    if (left <= 0) return 0;
    const int n = (frames < left) ? frames : (int)left;
    const float* src = pcm_.data() + (size_t)pos_ * srcChannels_;
    if (srcChannels_ == 2) {
        for (int i = 0; i < n * 2; ++i) out[i] = src[i];
    } else {
        for (int i = 0; i < n; ++i) {
            const float s = src[i];
            out[i * 2] = s;
            out[i * 2 + 1] = s;
        }
    }
    pos_ += n;
    return n;
}

}  // namespace galbox
