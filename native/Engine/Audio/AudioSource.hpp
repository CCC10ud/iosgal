// GalBox Native Engine - audio sources
//
// A source is anything that can produce 48 kHz interleaved stereo float PCM,
// which is what the mixer and the iOS output node consume. Opus (BGM) and
// Vorbis (voice / sound effects) both end up here, so the mixer never has to
// know which codec a channel came from.
#pragma once
#include <cstdint>
#include <string>

namespace galbox {

class AudioSource {
public:
    virtual ~AudioSource() = default;

    // Writes up to `frames` stereo frames into `out` (stride 2). Returns the
    // number actually written; 0 means the stream is finished (or failed).
    virtual int read(float* out, int frames) = 0;

    // Restart from the first audible sample (used by BGM looping).
    virtual void rewind() = 0;

    // Total audible frames when known (granule-derived), 0 when unknown.
    virtual int64_t totalFrames() const { return 0; }
    virtual int channels() const { return 2; }
    virtual const std::string& lastError() const { return err_; }

protected:
    std::string err_;
};

}  // namespace galbox
