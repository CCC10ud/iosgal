#include "OpusTrack.hpp"

#include <cstring>

#include <opus.h>

namespace galbox {

namespace {
constexpr int kOutRate = 48000;
constexpr int kMaxFrameSamples = 5760;  // 120 ms at 48 kHz, the Opus maximum
}  // namespace

OpusTrack::~OpusTrack() {
    if (decoder_) opus_decoder_destroy(decoder_);
    decoder_ = nullptr;
}

bool OpusTrack::open(const uint8_t* data, size_t size, std::string* err) {
    data_ = data;
    dataSize_ = size;
    emitted_ = 0;
    skipRemaining_ = 0;
    eof_ = false;
    pcm_.clear();
    pcmPos_ = 0;

    if (!reader_.parse(data, size, err)) return false;
    const OggReader::OpusHead head = reader_.opusHead();
    if (!head.valid) {
        if (err) *err = "不是 Ogg Opus 文件（缺少 OpusHead）";
        return false;
    }
    channels_ = head.channels;
    if (channels_ < 1 || channels_ > 2) {
        if (err) *err = "只支持 1/2 声道 Opus，实际 " + std::to_string(channels_);
        return false;
    }
    preSkip_ = head.preSkip;

    int opusErr = OPUS_OK;
    if (!decoder_) {
        decoder_ = opus_decoder_create(kOutRate, channels_, &opusErr);
    }
    if (!decoder_ || opusErr != OPUS_OK) {
        if (err) *err = "opus_decoder_create 失败: " + std::to_string(opusErr);
        return false;
    }

    // Packet 0 is OpusHead, packet 1 is OpusTags (may be missing in odd files).
    headerEnd_ = 1;
    if (reader_.packets().size() > 1) {
        const OggPacket& tags = reader_.packets()[1];
        const bool looksLikeTags =
            tags.size >= 8 && std::memcmp(tags.data, "OpusTags", 8) == 0;
        headerEnd_ = looksLikeTags ? 2 : 1;
    }
    pos_ = headerEnd_;
    resetDecoderState();

    const int64_t granule = reader_.lastGranule();
    if (granule > 0 && granule >= (int64_t)preSkip_)
        totalFrames_ = granule - (int64_t)preSkip_;
    else
        totalFrames_ = 0;

    scratch_.resize((size_t)kMaxFrameSamples * channels_);
    return true;
}

void OpusTrack::resetDecoderState() {
    if (decoder_) opus_decoder_ctl(decoder_, OPUS_RESET_STATE);
    skipRemaining_ = (int64_t)preSkip_;
    pcm_.clear();
    pcmPos_ = 0;
}

void OpusTrack::rewind() {
    pos_ = headerEnd_;
    emitted_ = 0;
    eof_ = false;
    resetDecoderState();
}

bool OpusTrack::pushStereo(const float* src, int frames) {
    if (!src || frames <= 0) return true;
    if (channels_ == 2) {
        pcm_.insert(pcm_.end(), src, src + (size_t)frames * 2);
        return true;
    }
    // Mono -> duplicate into both channels so the mixer stays 2-channel.
    pcm_.reserve(pcm_.size() + (size_t)frames * 2);
    for (int i = 0; i < frames; ++i) {
        pcm_.push_back(src[i]);
        pcm_.push_back(src[i]);
    }
    return true;
}

bool OpusTrack::decodeNextPacket() {
    const std::vector<OggPacket>& packets = reader_.packets();
    if (pos_ >= packets.size()) {
        if (loop_ && packets.size() > headerEnd_) {
            rewind();
        } else {
            eof_ = true;
            return false;
        }
    }
    const OggPacket& pkt = packets[pos_++];
    const int maxSamples = kMaxFrameSamples;
    int got = opus_decode_float(decoder_, pkt.data, (int)pkt.size, scratch_.data(),
                                maxSamples, 0);
    if (got < 0) {
        // A corrupt packet must not kill the whole track: skip it and let the
        // caller decide whether anything was produced at all.
        if (err_.empty()) err_ = "opus_decode_float 失败: " + std::to_string(got);
        return true;  // "handled, produced nothing"
    }
    int produced = got;
    const float* src = scratch_.data();

    // Drop the preskip samples (they are decoder warm-up, not audio).
    if (skipRemaining_ > 0) {
        const int drop = (int)((skipRemaining_ < produced) ? skipRemaining_ : produced);
        skipRemaining_ -= drop;
        produced -= drop;
        src += (size_t)drop * channels_;
    }
    // Trim the tail so the track lasts exactly granule - preskip frames.
    if (totalFrames_ > 0) {
        const int64_t left = totalFrames_ - emitted_;
        if (left <= 0) {
            eof_ = true;
            return false;
        }
        if (produced > left) produced = (int)left;
    }
    if (produced > 0) {
        pushStereo(src, produced);
        emitted_ += produced;
        if (totalFrames_ > 0 && emitted_ >= totalFrames_) {
            eof_ = true;
        }
    }
    return true;
}

int OpusTrack::read(float* out, int frames) {
    if (!out || frames <= 0 || !decoder_) return 0;
    int produced = 0;
    while (produced < frames) {
        const size_t availSamples = pcm_.size() - pcmPos_;
        const int availFrames = (int)(availSamples / (size_t)channels_);
        if (availFrames <= 0) {
            if (eof_) break;
            if (!decodeNextPacket()) break;
            if (pcm_.size() == pcmPos_) {
                // Nothing decoded but not EOF either (skipped bad packet).
                if (eof_) break;
            }
            continue;
        }
        const int n = (frames - produced) < availFrames ? (frames - produced) : availFrames;
        std::memcpy(out + (size_t)produced * 2, pcm_.data() + pcmPos_,
                    (size_t)n * 2 * sizeof(float));
        pcmPos_ += (size_t)n * 2;
        produced += n;
    }
    if (pcmPos_ >= pcm_.size()) {
        pcm_.clear();
        pcmPos_ = 0;
    }
    return produced;
}

}  // namespace galbox
