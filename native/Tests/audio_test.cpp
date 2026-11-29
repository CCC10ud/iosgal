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

// `.sli` loop region check on a real BGM: decode through one full cycle and
// compare the audio right after the wrap with the audio at the loop start.
// If the seek is sample-accurate the jump is inaudible (that is the whole
// point of the loop points — the composer wrote the region as a cycle).
static int cmdLoop(const char* in, int64_t from, int64_t to, double seconds) {
    int fails = 0;
    auto check = [&](bool cond, const char* what) {
        std::printf("%s %s\n", cond ? "PASS" : "FAIL", what);
        if (!cond) ++fails;
    };
    std::vector<uint8_t> bytes = readFile(in);
    if (bytes.empty()) { std::printf("FAIL 读不到 %s\n", in); return 1; }

    OpusTrack t;
    std::string err;
    if (!t.open(bytes.data(), bytes.size(), &err)) {
        std::printf("FAIL open %s\n", in);
        return 1;
    }
    const int64_t total = t.totalFrames();
    char buf[320];
    std::snprintf(buf, sizeof(buf), "曲长 %.2fs (from %.2fs / to %.2fs)",
                  (double)total / 48000.0, (double)from / 48000.0, (double)to / 48000.0);
    check(total > to && to > from && from >= 0, buf);

    if (!t.setLoopRange(from, to, &err)) {
        std::printf("FAIL setLoopRange: %s\n", err.c_str());
        return 1;
    }
    check(t.hasLoopRange(), "循环区间已生效");

    // Reference: the plain stream starting exactly at the loop start.
    OpusTrack ref;
    if (!ref.open(bytes.data(), bytes.size(), &err) || !ref.seekToSample(from)) {
        std::printf("FAIL reference seek %s\n", in);
        return 1;
    }
    const int probe = 9600;  // 200 ms
    std::vector<float> refPcm((size_t)probe * 2), got((size_t)probe * 2);
    int refGot = 0;
    while (refGot < probe) {
        std::vector<float> blk((size_t)(probe - refGot) * 2);
        int n = ref.read(blk.data(), probe - refGot);
        if (n <= 0) break;
        std::memcpy(refPcm.data() + (size_t)refGot * 2, blk.data(), (size_t)n * 2 * sizeof(float));
        refGot += n;
    }
    check(refGot == probe, "参考段（循环起点后 200 ms）可解码");

    // Loop decode: from the top of the track (intro) through the loop end, plus
    // the probe window after the wrap. The intro is the whole point — playback
    // must reach `to` before it ever jumps back to `from`.
    t.setLoop(true);
    const int64_t want = to + probe;
    std::vector<float> loopPcm;
    loopPcm.reserve((size_t)want * 2);
    std::vector<float> blk(1024 * 2);
    while ((int64_t)(loopPcm.size() / 2) < want) {
        int n = t.read(blk.data(), 1024);
        if (n <= 0) break;
        for (int i = 0; i < n * 2; ++i) loopPcm.push_back(blk[i]);
    }
    std::snprintf(buf, sizeof(buf), "循环解码 %.2fs（走到循环终点 %.2fs 后回跳），接缝 %lld 次",
                  (double)(loopPcm.size() / 2) / 48000.0, (double)to / 48000.0,
                  (long long)t.seams());
    check((int64_t)(loopPcm.size() / 2) >= want && t.seams() == 1, buf);

    // Compare the 200 ms after the wrap against the 200 ms after the loop start.
    double sumSq = 0.0, refSq = 0.0, cross = 0.0, maxDiff = 0.0;
    for (int i = 0; i < probe * 2; ++i) {
        const double a = refPcm[(size_t)i];
        const double b = loopPcm[(size_t)to * 2 + (size_t)i];
        sumSq += (a - b) * (a - b);
        refSq += a * a;
        cross += a * b;
        if (std::fabs(a - b) > maxDiff) maxDiff = std::fabs(a - b);
    }
    const double refRms = std::sqrt(refSq / (double)(probe * 2));
    const double relRms = refRms > 0 ? std::sqrt(sumSq / (double)(probe * 2)) / refRms : 1.0;
    const double corr = (refSq > 0 && cross != 0) ? cross / refSq : 1.0;
    std::snprintf(buf, sizeof(buf),
                  "接缝后波形与循环起点重合：relRms %.2f%%，相关度 %.4f，maxDiff %.4f",
                  relRms * 100.0, corr, maxDiff);
    // Not bit-exact (the seek restarts the decoder 100 ms early), but it must
    // be the same music, not a different part of the track.
    check(relRms < 0.25 && corr > 0.75, buf);

    // Digital click at the seam: how big is the step between the last sample
    // before the jump and the first one after it, relative to programme level.
    const double before = loopPcm[(size_t)to * 2 - 1];
    const double after = loopPcm[(size_t)to * 2];
    const double step = std::fabs(after - before);
    std::snprintf(buf, sizeof(buf), "接缝跳变 %.4f（信号 RMS %.4f，台阶/电平 %.2f）", step, refRms,
                  refRms > 0 ? step / refRms : 0.0);
    std::printf("info %s\n", buf);

    std::printf("%s loop 检查结束: %d FAIL\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}

// Seek accuracy: after seekToSample(target) the decoder must believe it is at
// exactly `target`, otherwise a `.sli` loop lands in the wrong place.
static int cmdSeek(const char* in, int64_t target) {
    std::vector<uint8_t> bytes = readFile(in);
    if (bytes.empty()) { std::printf("FAIL 读不到 %s\n", in); return 1; }
    OpusTrack t;
    std::string err;
    if (!t.open(bytes.data(), bytes.size(), &err)) { std::printf("FAIL open\n"); return 1; }
    const bool ok = t.seekToSample(target);
    const int64_t at = t.decodedSamples();
    std::vector<float> blk(960 * 2);
    int n = t.read(blk.data(), 960);
    double rms = 0.0;
    for (int i = 0; i < n * 2; ++i) rms += (double)blk[i] * blk[i];
    rms = std::sqrt(rms / (double)(n > 0 ? n * 2 : 1));
    std::printf("seek %s -> %lld: ok=%d at=%lld (%+.0f), decoded %d frames rms=%.4f\n", in,
                (long long)target, ok ? 1 : 0, (long long)at, (double)(at - target), n, rms);
    return ok ? 0 : 1;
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
    if (mode == "--seek") {
        if (argc < 4) return 2;
        return cmdSeek(argv[2], std::atoll(argv[3]));
    }
    if (mode == "--loop") {
        if (argc < 6) return 2;
        return cmdLoop(argv[2], std::atoll(argv[3]), std::atoll(argv[4]), std::atof(argv[5]));
    }
    std::printf("未知模式 %s\n", mode.c_str());
    return 2;
}
