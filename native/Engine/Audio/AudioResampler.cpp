#include "AudioResampler.hpp"

#include <cmath>

namespace galbox {

namespace {
constexpr int kTaps = 32;   // per side is 16; total 32 taps across the kernel span
constexpr double kPi = 3.14159265358979323846;

double sinc(double x) {
    if (x == 0.0) return 1.0;
    return std::sin(kPi * x) / (kPi * x);
}
}  // namespace

void resampleBuffer(const std::vector<float>& in, int inRate, int outRate, int channels,
                    std::vector<float>& out) {
    out.clear();
    if (channels <= 0 || inRate <= 0 || outRate <= 0) return;
    const int64_t inFrames = (int64_t)in.size() / channels;
    if (inFrames <= 0) return;
    if (inRate == outRate) {
        out = in;
        return;
    }
    const int64_t outFrames = (int64_t)std::ceil((double)inFrames * outRate / inRate);
    out.resize((size_t)outFrames * channels);

    // Band-limit when downsampling; 0.97 keeps a small guard band so the
    // kernel never rings right at Nyquist.
    const double cutoff = (inRate > outRate) ? 0.97 * (double)outRate / inRate : 0.97;
    const double ratio = (double)inRate / (double)outRate;
    const int half = kTaps / 2;

    for (int64_t o = 0; o < outFrames; ++o) {
        const double t = (double)o * ratio;
        const int64_t base = (int64_t)std::floor(t);
        const double frac = t - (double)base;
        double sum[kMaxChannels] = {0, 0};
        double wsum = 0.0;
        for (int k = -half + 1; k <= half; ++k) {
            const double x = (double)k - frac;
            const double arg = x * cutoff;
            const double w = sinc(arg) * cutoff * (0.5 + 0.5 * std::cos(kPi * x / (double)half));
            const int64_t idx = base + k;
            const int64_t clamped = idx < 0 ? 0 : (idx >= inFrames ? inFrames - 1 : idx);
            for (int c = 0; c < channels && c < kMaxChannels; ++c)
                sum[c] += (double)in[(size_t)clamped * channels + c] * w;
            wsum += w;
        }
        if (wsum != 0.0) {
            for (int c = 0; c < channels && c < kMaxChannels; ++c)
                out[(size_t)o * channels + c] = (float)(sum[c] / wsum);
        }
    }
}

}  // namespace galbox
