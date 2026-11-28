// GalBox Native Engine - Ogg page/packet reader (RFC 3533)
//
// Kirikiri stores every BGM as an Ogg Opus file (bgm\BGMxx.opus) and every
// voice / sound effect as an Ogg Vorbis file (voice\*.ogg, sound\*.ogg).
// iOS/AVFoundation decodes neither of those containers, so the engine has to
// demux the packets itself and hand them to the vendored decoders.
//
// Only the first logical stream is exposed: every file in this game carries
// exactly one (serial number taken from the BOS page). Interleaved chained
// streams are rejected instead of silently mis-decoded.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace galbox {

struct OggPacket {
    const uint8_t* data = nullptr;  // points into the caller's buffer, or into
    size_t size = 0;                // the reader's own copy for split packets
    int64_t granule = -1;           // granule of the page this packet ended on
    bool bos = false;               // first packet of the logical stream
    bool eos = false;               // last packet of the logical stream
};

class OggReader {
public:
    // Parses `bytes`. The buffer is owned by the caller and must outlive this
    // reader; packets that span pages are copied internally.
    bool parse(const uint8_t* bytes, size_t size, std::string* err);

    const std::vector<OggPacket>& packets() const { return packets_; }
    int serial() const { return serial_; }
    int64_t lastGranule() const { return lastGranule_; }
    int pageCount() const { return pageCount_; }
    size_t splitPacketCount() const { return copies_.size(); }

    // ---- codec headers (both Opus and Vorbis put them in the first packets) --
    // Opus: "OpusHead"(version, channels, preSkip, inputRate, gain, mapping).
    struct OpusHead {
        bool valid = false;
        uint8_t version = 0;
        uint8_t channels = 0;
        uint16_t preSkip = 0;
        uint32_t inputRate = 0;
        int16_t outputGain = 0;
        uint8_t mappingFamily = 0;
    };
    OpusHead opusHead() const { return opusHead_; }

    // Vorbis identification header: channels / sample rate.
    struct VorbisId {
        bool valid = false;
        uint8_t channels = 0;
        uint32_t sampleRate = 0;
        int32_t nominalBitrate = 0;
    };
    VorbisId vorbisId() const { return vorbisId_; }

private:
    std::vector<OggPacket> packets_;
    // Copies of packets that span pages. vector<vector> is deliberate: moving
    // the outer vector never moves the inner buffers, so packet data pointers
    // stay valid while parsing continues.
    std::vector<std::vector<uint8_t>> copies_;
    int serial_ = -1;
    int64_t lastGranule_ = -1;
    int pageCount_ = 0;
    OpusHead opusHead_;
    VorbisId vorbisId_;
};

// Little-endian helpers used by the audio readers.
inline uint16_t le16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t le32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}
inline uint64_t le64(const uint8_t* p) {
    return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32);
}

}  // namespace galbox
