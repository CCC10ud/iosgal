// 独立 TLG 解码自测：tlg_test <in.tlg> <out.png> [expected.raw] [colors]
// expected.raw + colors 给了就逐像素比对（colors=4 是 BGRA，3 是 BGR，1 是灰度），
// 用于回归里把「解码结果 == 编码前的原始像素」钉死。
#include "../native/Host/TlgDecoder.h"

#include <zlib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static void PutU32(std::vector<unsigned char> &v, unsigned int x) {
    v.push_back((unsigned char)(x >> 24));
    v.push_back((unsigned char)(x >> 16));
    v.push_back((unsigned char)(x >> 8));
    v.push_back((unsigned char)x);
}

static void PutChunk(std::vector<unsigned char> &png, const char *type,
                     const std::vector<unsigned char> &data) {
    PutU32(png, (unsigned int)data.size());
    size_t at = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    unsigned int crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, &png[at], (unsigned int)(png.size() - at));
    PutU32(png, crc);
}

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: tlg_test <in.tlg> <out.png>\n");
        return 2;
    }
    FILE *f = std::fopen(argv[1], "rb");
    if (!f) {
        std::fprintf(stderr, "open failed: %s\n", argv[1]);
        return 2;
    }
    std::vector<unsigned char> in;
    unsigned char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) in.insert(in.end(), buf, buf + n);
    std::fclose(f);

    std::printf("file=%s bytes=%zu tlg=%d\n", argv[1], in.size(),
                (int)TlgIsTlg(in.empty() ? nullptr : in.data(), in.size()));

    std::vector<unsigned char> rgba;
    int w = 0, h = 0;
    std::string err;
    if (!TlgDecode(in, rgba, &w, &h, &err)) {
        std::printf("decode failed: %s\n", err.c_str());
        return 1;
    }
    std::printf("decoded %dx%d rgba=%zu\n", w, h, rgba.size());

    // 简单统计，便于判断是不是一片黑/一片 0
    unsigned long long sum = 0;
    int minv = 255, maxv = 0;
    for (size_t i = 0; i < rgba.size(); i += 4) {
        unsigned v = rgba[i];
        sum += v;
        if ((int)v < minv) minv = (int)v;
        if ((int)v > maxv) maxv = (int)v;
    }
    std::printf("R avg=%.2f min=%d max=%d\n",
                (double)sum / (double)(rgba.size() / 4), minv, maxv);

    int verify_bad = -1;
    if (argc >= 5) {
        FILE *rf = std::fopen(argv[3], "rb");
        if (!rf) {
            std::printf("verify=OPEN_FAIL\n");
            return 1;
        }
        std::vector<unsigned char> raw((size_t)w * h * (size_t)std::atoi(argv[4]));
        size_t got = std::fread(raw.data(), 1, raw.size(), rf);
        std::fclose(rf);
        int colors = std::atoi(argv[4]);
        if (got != raw.size()) {
            std::printf("verify=SIZE_FAIL got=%zu want=%zu\n", got, raw.size());
            return 1;
        }
        verify_bad = 0;
        for (size_t i = 0, np = (size_t)w * h; i < np; ++i) {
            unsigned char er, eg, eb, ea;
            if (colors == 4) {
                eb = raw[i * 4 + 0]; eg = raw[i * 4 + 1];
                er = raw[i * 4 + 2]; ea = raw[i * 4 + 3];
            } else if (colors == 3) {
                eb = raw[i * 3 + 0]; eg = raw[i * 3 + 1]; er = raw[i * 3 + 2]; ea = 255;
            } else {
                er = eg = eb = raw[i]; ea = 255;
            }
            if (rgba[i * 4 + 0] != er || rgba[i * 4 + 1] != eg ||
                rgba[i * 4 + 2] != eb || rgba[i * 4 + 3] != ea) {
                if (verify_bad == 0)
                    std::printf("verify first mismatch at px %zu (want %d,%d,%d,%d got %d,%d,%d,%d)\n",
                                i, er, eg, eb, ea, rgba[i * 4], rgba[i * 4 + 1],
                                rgba[i * 4 + 2], rgba[i * 4 + 3]);
                ++verify_bad;
            }
        }
        std::printf("verify=%s bad=%d\n", verify_bad == 0 ? "OK" : "MISMATCH", verify_bad);
    }

    std::vector<unsigned char> raw;
    raw.reserve((size_t)h * (w * 4 + 1));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + (size_t)y * w * 4,
                   rgba.begin() + (size_t)(y + 1) * w * 4);
    }
    uLongf clen = compressBound((uLong)raw.size());
    std::vector<unsigned char> comp(clen);
    if (compress2(comp.data(), &clen, raw.data(), (uLong)raw.size(), 6) != Z_OK) {
        std::printf("zlib failed\n");
        return 1;
    }
    comp.resize(clen);

    std::vector<unsigned char> png;
    const unsigned char sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    png.insert(png.end(), sig, sig + 8);
    std::vector<unsigned char> ihdr;
    PutU32(ihdr, (unsigned int)w);
    PutU32(ihdr, (unsigned int)h);
    ihdr.push_back(8);
    ihdr.push_back(6);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    PutChunk(png, "IHDR", ihdr);
    PutChunk(png, "IDAT", comp);
    PutChunk(png, "IEND", std::vector<unsigned char>());

    FILE *o = std::fopen(argv[2], "wb");
    if (!o) {
        std::printf("write failed\n");
        return 1;
    }
    std::fwrite(png.data(), 1, png.size(), o);
    std::fclose(o);
    std::printf("png=%s bytes=%zu\n", argv[2], png.size());
    return 0;
}
