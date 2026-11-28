// GalBox Native Engine - sample rate conversion
//
// BGM and voice are already 48 kHz, but the 384 sound effects are 44.1 kHz
// Ogg Vorbis. The mixer renders one 48 kHz stream, so those get converted once
// when the clip is loaded (they are short, so a windowed-sinc kernel is cheap
// and leaves no audible aliasing -- a plain linear interpolation measured 12%
// relative error against ffmpeg's swresample).
#pragma once
#include <cstdint>
#include <vector>

namespace galbox {

constexpr int kMaxChannels = 2;

// Resamples `in` (interleaved, `channels` wide) from inRate to outRate.
void resampleBuffer(const std::vector<float>& in, int inRate, int outRate, int channels,
                    std::vector<float>& out);

}  // namespace galbox
