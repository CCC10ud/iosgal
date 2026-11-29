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
    loopFrom_ = 0;
    loopTo_ = 0;
    seams_ = 0;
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

bool OpusTrack::setLoopRange(int64_t from, int64_t to, std::string* err) {
    loopFrom_ = 0;
    loopTo_ = 0;
    if (from == 0 && to == 0) return true;  // no loop region requested
    if (from < 0 || to <= 0 || from >= to) {
        if (err) *err = "循环点非法: from=" + std::to_string(from) + " to=" + std::to_string(to);
        return false;
    }
    if (totalFrames_ > 0 && to > totalFrames_) {
        if (err) *err = "循环终点超过曲长: to=" + std::to_string(to) + " 帧长=" +
                        std::to_string(totalFrames_);
        return false;
    }
    // A sub-100 ms "loop" would spin the decoder for no audible reason; the
    // real files are minutes long, so treat it as broken metadata.
    if (to - from < 4800) {
        if (err) *err = "循环区间过短: " + std::to_string(to - from) + " 采样";
        return false;
    }
    loopFrom_ = from;
    loopTo_ = to;
    return true;
}

bool OpusTrack::seekToSample(int64_t target) {
    if (!decoder_) return false;
    const std::vector<OggPacket>& packets = reader_.packets();
    if (packets.empty()) return false;
    if (target < 0) target = 0;
    if (totalFrames_ > 0 && target >= totalFrames_) target = totalFrames_ - 1;

    // Start one page (or ~100 ms) before the target so the decoder has
    // pre-roll: Opus frames overlap, and starting cold on the exact packet
    // would clip the first frame and click at the seam.
    int64_t warm = target - 4800;
    if (warm < 0) warm = 0;

    size_t lo = headerEnd_, hi = packets.size();
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const OggPacket& p = packets[mid];
        const int64_t end = (p.granule >= 0) ? (p.granule - (int64_t)preSkip_) : -1;
        if (end >= 0 && end <= warm) lo = mid + 1;
        else hi = mid;
    }
    pos_ = lo;

    int64_t start = 0;
    if (lo > headerEnd_ && packets[lo - 1].granule >= 0) {
        start = packets[lo - 1].granule - (int64_t)preSkip_;
        if (start < 0) start = 0;
    }
    resetDecoderState();
    skipRemaining_ = 0;  // preskip only applies to the very first packet
    eof_ = false;
    emitted_ = start;

    const int64_t wanted = target - start;  // frames to produce before landing
    while ((int64_t)(pcm_.size() / (size_t)channels_) < wanted && pos_ < packets.size()) {
        if (!decodeNextPacket()) break;
    }
    if (wanted > 0) {
        size_t drop = (size_t)wanted * (size_t)channels_;
        if (drop > pcm_.size()) drop = pcm_.size();
        pcmPos_ = drop;
    }
    return true;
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
        // No wrap-around here: read() owns the "loop or stop" decision, because
        // a `.sli` region jumps back into the middle of the track rather than
        // to its start.
        eof_ = true;
        return false;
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
    // Trim the tail so the track lasts exactly the loop end (or, for a track
    // with no `.sli` region, granule - preskip frames).
    const int64_t limit = hasLoopRange() ? loopTo_ : totalFrames_;
    if (limit > 0) {
        const int64_t left = limit - emitted_;
        if (left <= 0) {
            eof_ = true;
            return false;
        }
        if (produced > left) produced = (int)left;
    }
    if (produced > 0) {
        pushStereo(src, produced);
        emitted_ += produced;
        if (limit > 0 && emitted_ >= limit) eof_ = true;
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
            // Either the `.sli` region ended (wrap back to its start) or the
            // file ran out (whole-track loop, if the tag asked for one).
            if (eof_ || (hasLoopRange() && emitted_ >= loopTo_)) {
                if (!loop_) break;
                if (hasLoopRange()) {
                    if (!seekToSample(loopFrom_)) break;
                } else {
                    rewind();
                }
                ++seams_;
                continue;
            }
            if (!decodeNextPacket()) break;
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
