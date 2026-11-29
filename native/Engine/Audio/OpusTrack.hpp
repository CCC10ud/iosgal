// GalBox Native Engine - Ogg Opus track (BGM)
//
// The game ships 55 BGM files as Ogg Opus (`bgm\BGMxx.opus`, 48 kHz stereo,
// preskip 0). iOS only decodes Opus from iOS 17 onwards and never from an Ogg
// container, so the engine demuxes the packets itself (OggReader) and feeds
// them to the vendored libopus decoder.
//
// Decoding is pull-driven: read() decodes ahead one packet at a time, so a
// 3+ minute track never has to be held in memory as PCM (5 MB compressed ->
// 41 MB if fully decoded).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../Audio/AudioSource.hpp"
#include "OggReader.hpp"

struct OpusDecoder;

namespace galbox {

class OpusTrack : public AudioSource {
public:
    OpusTrack() = default;
    ~OpusTrack() override;

    // `data` must stay alive for the lifetime of this track (stb/opus decoders
    // read packet bytes out of it).
    bool open(const uint8_t* data, size_t size, std::string* err);

    int read(float* out, int frames) override;
    void rewind() override;
    int64_t totalFrames() const override { return totalFrames_; }
    int channels() const override { return channels_; }

    void setLoop(bool loop) { loop_ = loop; }
    bool loop() const { return loop_; }

    // Loop region taken from the track's `.sli` file, in audible 48 kHz
    // samples: playback runs 0 -> to, jumps back to from, repeats from..to.
    // (Kirikiri's file spells the jump point `From` and the landing point
    // `To`, i.e. From > To; see SliLoop.hpp.)
    bool setLoopRange(int64_t from, int64_t to, std::string* err);
    bool hasLoopRange() const { return loopTo_ > loopFrom_; }
    int64_t loopFrom() const { return loopFrom_; }
    int64_t loopTo() const { return loopTo_; }
    // How many times playback jumped back to the loop start (tests / status).
    int64_t seams() const { return seams_; }

    // Jumps the decoder to an audible sample position, costing one page worth
    // of decode-ahead (not a full re-decode of the track).
    bool seekToSample(int64_t target);

    int packetCount() const { return (int)reader_.packets().size(); }
    uint16_t preSkip() const { return preSkip_; }
    int64_t decodedSamples() const { return emitted_; }
    bool finished() const { return eof_; }

private:
    bool decodeNextPacket();
    bool pushStereo(const float* src, int frames);
    void resetDecoderState();

    OggReader reader_;
    OpusDecoder* decoder_ = nullptr;
    const uint8_t* data_ = nullptr;
    size_t dataSize_ = 0;
    size_t headerEnd_ = 0;      // packet index of the first audio packet
    size_t pos_ = 0;            // next packet to decode
    int channels_ = 2;
    uint16_t preSkip_ = 0;
    int64_t totalFrames_ = 0;   // granule - preskip (0 when unknown)
    int64_t emitted_ = 0;       // audible frames already produced
    int64_t skipRemaining_ = 0; // preskip samples still to drop
    bool loop_ = false;
    bool eof_ = false;
    int64_t loopFrom_ = 0;      // 0/0 = no .sli loop region
    int64_t loopTo_ = 0;
    int64_t seams_ = 0;         // jumps back to loopFrom_ since open()

    // Decoded look-ahead, interleaved stereo 48 kHz.
    std::vector<float> pcm_;
    size_t pcmPos_ = 0;         // sample (not frame) index into pcm_
    std::vector<float> scratch_;  // decoder output for the current packet
};

}  // namespace galbox
