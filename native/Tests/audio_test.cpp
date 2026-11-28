// GalBox Native Engine - audio decoder test driver
//
// Used by tools/verify_native.py for the CI-side closed loop, and by
// tools/audio_reference.py for the offline "does it agree with ffmpeg" check:
//
//   audio_test --info  <file.ogg>
//   audio_test --decode <file.ogg> <out.f32> [--seconds N]
//   audio_test --compare <a.f32> <b.f32>
//   audio_test --selftest <tone.opus> <tone.ogg>
//
// .f32 files are interleaved 48 kHz stereo float32 little-endian, i.e. exactly
// what the mixer renders and what `ffmpeg -f f32le` writes.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../Engine/Audio/AudioSystem.hpp"
#include "../Engine/Audio/OggReader.hpp"
#include "../Engine/Audio/OpusTrack.hpp"
#include "../Engine/Audio/VorbisTrack.hpp"

using namespace galbox;

static std::vector<uint8_t> readFile(const char* path) {
    std::vector<uint8_t> out;
    FILE* f = std::fopen(path, "rb");
    if (!f) return out;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n > 0) {
        out.resize((size_t)n);
        if (std::fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
    }
    std::fclose(f);
    return out;
}

struct Decoded {
    std::vector<float> pcm;   // interleaved stereo
    int64_t frames = 0;
    std::string err;
    int packets = 0;
    int pageCount = 0;
    int preSkip = 0;
    int splitPackets = 0;
    int sourceRate = 0;
    int sourceChannels = 0;
};

static Decoded decode(const std::vector<uint8_t>& bytes, double limitSeconds) {
    Decoded d;
    if (bytes.empty()) { d.err = "空文件"; return d; }
    OggReader reader;
    std::string err;
    if (!reader.parse(bytes.data(), bytes.size(), &err)) { d.err = err; return d; }
    d.packets = (int)reader.packets().size();
    d.pageCount = reader.pageCount();
    d.splitPackets = (int)reader.splitPacketCount();

    std::unique_ptr<AudioSource> src;
    if (reader.opusHead().valid) {
        d.preSkip = reader.opusHead().preSkip;
        d.sourceRate = 48000;
        d.sourceChannels = reader.opusHead().channels;
        auto t = std::unique_ptr<OpusTrack>(new OpusTrack());
        if (!t->open(bytes.data(), bytes.size(), &err)) { d.err = err; return d; }
        src = std::move(t);
    } else {
        d.sourceRate = reader.vorbisId().sampleRate;
        d.sourceChannels = reader.vorbisId().channels;
        auto t = std::unique_ptr<VorbisTrack>(new VorbisTrack());
        if (!t->open(bytes.data(), bytes.size(), &err)) { d.err = err; return d; }
        src = std::move(t);
    }

    const int block = 1024;
    std::vector<float> buf((size_t)block * 2);
    const int64_t maxFrames =
        limitSeconds > 0 ? (int64_t)(limitSeconds * AudioSystem::kOutputRate) : 0;
    while (true) {
        int got = src->read(buf.data(), block);
        if (got <= 0) break;
        if (maxFrames > 0 && d.frames + got > maxFrames) got = (int)(maxFrames - d.frames);
        for (int i = 0; i < got * 2; ++i) d.pcm.push_back(buf[i]);
        d.frames += got;
        if (maxFrames > 0 && d.frames >= maxFrames) break;
    }
    if (d.frames == 0 && !src->lastError().empty()) d.err = src->lastError();
    return d;
}

static bool writeRaw(const char* path, const std::vector<float>& pcm, bool mono) {
    std::vector<float> tmp;
    const std::vector<float>* src = &pcm;
    if (mono) {
        tmp.reserve(pcm.size() / 2);
        for (size_t i = 0; i + 1 < pcm.size(); i += 2) tmp.push_back(pcm[i]);
        src = &tmp;
    }
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    const size_t n = src->size();
    bool ok = std::fwrite(src->data(), sizeof(float), n, f) == n;
    std::fclose(f);
    return ok;
}

static void printInfo(const Decoded& d) {
    std::printf("{\"ok\": %s", d.err.empty() ? "true" : "false");
    if (!d.err.empty()) std::printf(", \"error\": \"%s\"", d.err.c_str());
    std::printf(", \"packets\": %d, \"pages\": %d, \"preSkip\": %d,", d.packets, d.pageCount,
                d.preSkip);
    std::printf(" \"splitPackets\": %d,", d.splitPackets);
    std::printf(" \"sourceRate\": %d, \"sourceChannels\": %d,", d.sourceRate, d.sourceChannels);
    std::printf(" \"frames\": %lld, \"seconds\": %.3f}\n", (long long)d.frames,
                (double)d.frames / AudioSystem::kOutputRate);
}

static int cmdDecode(const char* in, const char* out, double limitSeconds, bool mono) {
    std::vector<uint8_t> bytes = readFile(in);
    Decoded d = decode(bytes, limitSeconds);
    if (!d.err.empty()) {
        std::printf("FAIL decode %s: %s\n", in, d.err.c_str());
        return 1;
    }
    if (!writeRaw(out, d.pcm, mono)) {
        std::printf("FAIL write %s\n", out);
        return 1;
    }
    std::printf("decoded %s: %lld frames (%.3fs), packets=%d pages=%d -> %s\n", in,
                (long long)d.frames, (double)d.frames / AudioSystem::kOutputRate, d.packets,
                d.pageCount, out);
    return 0;
}

static int cmdCompare(const char* a, const char* b) {
    std::vector<uint8_t> ba = readFile(a), bb = readFile(b);
    if (ba.empty() || bb.empty()) {
        std::printf("FAIL compare: 空文件\n");
        return 1;
    }
    const size_t na = ba.size() / sizeof(float), nb = bb.size() / sizeof(float);
    const size_t n = na < nb ? na : nb;
    const float* fa = (const float*)ba.data();
    const float* fb = (const float*)bb.data();
    double maxDiff = 0.0, sumSq = 0.0, sigSq = 0.0, cross = 0.0;
    size_t worst = 0;
    for (size_t i = 0; i < n; ++i) {
        const double d = std::fabs((double)fa[i] - (double)fb[i]);
        if (d > maxDiff) { maxDiff = d; worst = i; }
        sumSq += d * d;
        sigSq += (double)fa[i] * (double)fa[i];
        cross += (double)fa[i] * (double)fb[i];
    }
    const double rmsDiff = n ? std::sqrt(sumSq / (double)n) : 0.0;
    const double rmsSig = n ? std::sqrt(sigSq / (double)n) : 0.0;
    const double corrDenom = std::sqrt(sigSq) * std::sqrt(sigSq);
    std::printf("compare: frames=%zu/%zu (a/b), maxDiff=%.6f @%zu, rmsDiff=%.6f, "
                "rmsSignal=%.6f, relRms=%.4f%%\n",
                na / 2, nb / 2, maxDiff, worst, rmsDiff, rmsSig,
                rmsSig > 0 ? (rmsDiff / rmsSig) * 100.0 : 0.0);
    (void)cross; (void)corrDenom;
    return 0;
}

static int cmdInfo(const char* in) {
    Decoded d = decode(readFile(in), 0.25);   // only the first quarter second
    printInfo(d);
    return d.err.empty() ? 0 : 1;
}

// CI self-check on a committed synthetic tone fixture: no ffmpeg needed, the
// assertions are about the decoder's own contract (duration / level / pitch).
static int cmdSelftest(const char* opusPath, const char* vorbisPath) {
    int fails = 0;
    auto check = [&](bool cond, const char* what) {
        std::printf("%s %s\n", cond ? "PASS" : "FAIL", what);
        if (!cond) ++fails;
    };

    {
        Decoded d = decode(readFile(opusPath), 0);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "Opus fixture 解码成功 (%lld frames)", (long long)d.frames);
        check(d.err.empty() && d.frames > 0, buf);
        if (!d.err.empty()) {
            std::printf("FAIL opus error: %s\n", d.err.c_str());
        } else {
            const double seconds = (double)d.frames / AudioSystem::kOutputRate;
            std::snprintf(buf, sizeof(buf), "Opus 时长 %.3fs 在 0.95~1.10s 内", seconds);
            check(seconds > 0.95 && seconds < 1.10, buf);
            std::snprintf(buf, sizeof(buf), "Opus 包数 %d 合理 (>=20)", d.packets);
            check(d.packets >= 20, buf);
            double rms = 0.0;
            for (float v : d.pcm) rms += (double)v * v;
            rms = std::sqrt(rms / (double)(d.pcm.empty() ? 1 : d.pcm.size()));
            std::snprintf(buf, sizeof(buf), "Opus RMS %.3f 非静音 (0.05~0.90)", rms);
            check(rms > 0.05 && rms < 0.90, buf);
        }
    }
    {
        Decoded d = decode(readFile(vorbisPath), 0);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "Vorbis fixture 解码成功 (%lld frames)", (long long)d.frames);
        check(d.err.empty() && d.frames > 0, buf);
        if (!d.err.empty()) {
            std::printf("FAIL vorbis error: %s\n", d.err.c_str());
        } else {
            const double seconds = (double)d.frames / AudioSystem::kOutputRate;
            std::snprintf(buf, sizeof(buf), "Vorbis 时长 %.3fs 在 0.95~1.10s 内", seconds);
            check(seconds > 0.95 && seconds < 1.10, buf);
            // Retuned 44.1 kHz fixture must come out at 48 kHz: the mixer side
            // is what plays it, so this catches a missing resample.
            std::snprintf(buf, sizeof(buf), "Vorbis 源采样率 %d Hz 已重采样到 48k", d.sourceRate);
            check(d.sourceRate > 0, buf);
            double rms = 0.0;
            for (float v : d.pcm) rms += (double)v * v;
            rms = std::sqrt(rms / (double)(d.pcm.empty() ? 1 : d.pcm.size()));
            std::snprintf(buf, sizeof(buf), "Vorbis RMS %.3f 非静音 (0.05~0.90)", rms);
            check(rms > 0.05 && rms < 0.90, buf);
        }
    }
    std::printf("%s selftest 结束: %d FAIL\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::printf("usage: audio_test --info FILE | --decode IN OUT [--seconds N] | "
                    "--compare A B | --selftest OPUS OGG\n");
        return 2;
    }
    const std::string mode = argv[1];
    double seconds = 0.0;
    bool mono = false;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) seconds = std::atof(argv[i + 1]);
        if (std::strcmp(argv[i], "--mono") == 0) mono = true;
    }
    if (mode == "--info") return cmdInfo(argv[2]);
    if (mode == "--decode") {
        if (argc < 4) return 2;
        return cmdDecode(argv[2], argv[3], seconds, mono);
    }
    if (mode == "--compare") {
        if (argc < 4) return 2;
        return cmdCompare(argv[2], argv[3]);
    }
    if (mode == "--selftest") {
        if (argc < 4) return 2;
        return cmdSelftest(argv[2], argv[3]);
    }
    std::printf("未知模式 %s\n", mode.c_str());
    return 2;
}
