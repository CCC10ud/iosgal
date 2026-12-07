#include "TlgDecoder.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace {

// ---------------------------------------------------------------- 基础读取
struct Reader {
    const unsigned char *p = nullptr;
    size_t n = 0;
    size_t pos = 0;

    bool U8(unsigned char &v) {
        if (pos + 1 > n) return false;
        v = p[pos++];
        return true;
    }
    bool U32(uint32_t &v) {
        if (pos + 4 > n) return false;
        v = (uint32_t)p[pos] | ((uint32_t)p[pos + 1] << 8) |
            ((uint32_t)p[pos + 2] << 16) | ((uint32_t)p[pos + 3] << 24);
        pos += 4;
        return true;
    }
    bool Bytes(unsigned char *dst, size_t len) {
        if (pos + len > n) return false;
        if (len) std::memcpy(dst, p + pos, len);
        pos += len;
        return true;
    }
    void Skip(size_t len) { pos = std::min(n, pos + len); }
    void Seek(size_t abs) { pos = std::min(n, abs); }
};

// ------------------------------------------------- TLG5/TLG6 共用的 LZSS 解压
// 与 Kirikiri 的 TVP 实现一致：1 字节 flag 带 8 个 token，回溯窗口 4096，
// 回溯长度 3..18（18 表示后面再跟一字节扩展长度）。
size_t SlideDecompress(unsigned char *out, size_t outcap,
                       const unsigned char *in, size_t insize,
                       unsigned char *text, size_t r) {
    uint32_t flags = 0;
    size_t inpos = 0, outpos = 0;
    while (inpos < insize && outpos < outcap) {
        flags >>= 1;
        if ((flags & 256) == 0) {
            flags = (uint32_t)in[inpos] | 0xff00u;
            ++inpos;
        }
        if (flags & 1) {
            if (inpos + 2 > insize) break;
            size_t mpos = (size_t)in[inpos] | ((size_t)(in[inpos + 1] & 0x0f) << 8);
            size_t mlen = ((size_t)(in[inpos + 1] & 0xf0) >> 4) + 3;
            inpos += 2;
            if (mlen == 18) {
                if (inpos >= insize) break;
                mlen += in[inpos++];
            }
            while (mlen > 0 && outpos < outcap) {
                unsigned char c = text[mpos];
                out[outpos++] = c;
                text[r] = c;
                r = (r + 1) & 4095;
                mpos = (mpos + 1) & 4095;
                --mlen;
            }
        } else {
            if (inpos >= insize) break;
            unsigned char c = in[inpos++];
            out[outpos++] = c;
            text[r] = c;
            r = (r + 1) & 4095;
        }
    }
    return r;
}

// --------------------------------------------------------------- TLG6 位表
const int kGolombNCount = 4;
const int kLeadingZeroBits = 12;
const int kLeadingZeroSize = 1 << kLeadingZeroBits;

const uint16_t kGolombCompressed[kGolombNCount][9] = {
    {3, 7, 15, 27, 63, 108, 223, 448, 130},
    {3, 5, 13, 24, 51, 95, 192, 384, 257},
    {2, 5, 12, 21, 39, 86, 155, 320, 384},
    {2, 3, 9, 18, 33, 61, 129, 258, 511},
};

struct GolombTables {
    uint8_t leading_zero[kLeadingZeroSize];
    int8_t bit_length[kGolombNCount * 2 * 128][kGolombNCount];

    GolombTables() {
        for (int i = 0; i < kLeadingZeroSize; ++i) {
            int cnt = 0;
            int j = 1;
            while (j != kLeadingZeroSize && (i & j) == 0) {
                j <<= 1;
                ++cnt;
            }
            ++cnt;
            if (j == kLeadingZeroSize) cnt = 0;
            leading_zero[i] = (uint8_t)cnt;
        }
        int total = kGolombNCount * 2 * 128;
        for (int a = 0; a < total; ++a)
            for (int n = 0; n < kGolombNCount; ++n) bit_length[a][n] = 0;
        for (int n = 0; n < kGolombNCount; ++n) {
            int a = 0;
            for (int i = 0; i < 9; ++i) {
                for (int k = 0; k < (int)kGolombCompressed[n][i]; ++k) {
                    if (a < total) bit_length[a][n] = (int8_t)i;
                    ++a;
                }
            }
        }
    }
};

const GolombTables &Tables() {
    static GolombTables t;
    return t;
}

inline uint32_t Fetch32(const unsigned char *d, size_t len, size_t loc) {
    if (loc + 4 > len) return 0;  // 尾部越界按 0 处理（等价于 rust 版的报错收敛）
    return (uint32_t)d[loc] | ((uint32_t)d[loc + 1] << 8) |
           ((uint32_t)d[loc + 2] << 16) | ((uint32_t)d[loc + 3] << 24);
}

// ------------------------------------------------------------- 打包运算助手
inline uint32_t MakeGtMask(uint32_t a, uint32_t b) {
    uint32_t tmp2 = ~b;
    uint32_t tmp = (((a & tmp2) + (((a ^ tmp2) >> 1) & 0x7f7f7f7fu)) & 0x80808080u);
    return ((tmp >> 7) + 0x7f7f7f7fu) ^ 0x7f7f7f7fu;
}

inline uint32_t PackedBytesAdd(uint32_t a, uint32_t b) {
    uint32_t tmp = ((((a & b) << 1) + ((a ^ b) & 0xfefefefeu)) & 0x01010100u);
    return a + b - tmp;
}

inline uint32_t Med2(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t aa_gt_bb = MakeGtMask(a, b);
    uint32_t a_xor_b_and_aa_gt_bb = (a ^ b) & aa_gt_bb;
    uint32_t aa = a_xor_b_and_aa_gt_bb ^ a;
    uint32_t bb = a_xor_b_and_aa_gt_bb ^ b;
    uint32_t n = MakeGtMask(c, bb);
    uint32_t nn = MakeGtMask(aa, c);
    uint32_t m = ~(n | nn);
    return (n & aa) | (nn & bb) | ((bb & m) - (c & m) + (aa & m));
}

inline uint32_t Med(uint32_t a, uint32_t b, uint32_t c, uint32_t v) {
    return PackedBytesAdd(Med2(a, b, c), v);
}

inline uint32_t AvgPacked(uint32_t x, uint32_t y) {
    return (x & y) + ((((x ^ y) & 0xfefefefeu) >> 1)) + ((x ^ y) & 0x01010101u);
}

inline uint32_t Avg(uint32_t a, uint32_t b, uint32_t v) {
    return PackedBytesAdd(AvgPacked(a, b), v);
}

inline uint32_t CalV(uint8_t b, uint8_t g, uint8_t r, uint8_t a) {
    return (0xff0000u & ((uint32_t)r << 16)) + (0xff00u & ((uint32_t)g << 8)) +
           (0xffu & (uint32_t)b) + ((uint32_t)a << 24);
}

// ------------------------------------------------------------ TLG6 Golomb 解码
// 按像素通道解出 pixelbuf：is_first=true 时整像素写，否则只写第 c 个字节。
bool DecodeGolombValues(uint32_t *pixelbuf, size_t pixel_count,
                        const unsigned char *bit_pool, size_t bit_pool_len,
                        bool is_first, int c) {
    const GolombTables &tb = Tables();
    int n = kGolombNCount - 1;
    uint32_t a = 0;
    int bit_pos = 1;
    unsigned char zero = (bit_pool_len && (bit_pool[0] & 1)) ? 0 : 1;
    size_t index = 0;
    size_t bit_pool_index = 0;
    while (index < pixel_count) {
        int32_t count;
        {
            uint32_t t = Fetch32(bit_pool, bit_pool_len, bit_pool_index) >> bit_pos;
            uint8_t b = tb.leading_zero[(size_t)t & (kLeadingZeroSize - 1)];
            int32_t bit_count = (int32_t)b;
            while (b == 0) {
                bit_count += kLeadingZeroBits;
                bit_pos += kLeadingZeroBits;
                bit_pool_index += (size_t)bit_pos >> 3;
                bit_pos &= 7;
                t = Fetch32(bit_pool, bit_pool_len, bit_pool_index) >> bit_pos;
                b = tb.leading_zero[(size_t)t & (kLeadingZeroSize - 1)];
                bit_count += (int32_t)b;
            }
            bit_pos += b;
            bit_pool_index += (size_t)bit_pos >> 3;
            bit_pos &= 7;
            bit_count -= 1;
            count = (int32_t)1 << bit_count;
            count += (int32_t)((Fetch32(bit_pool, bit_pool_len, bit_pool_index) >> bit_pos) &
                               (uint32_t)(count - 1));
            bit_pos += bit_count;
            bit_pool_index += (size_t)bit_pos >> 3;
            bit_pos &= 7;
        }
        if (zero != 0) {
            while (count > 0 && index < pixel_count) {
                if (is_first) {
                    pixelbuf[index] = 0;
                } else {
                    unsigned char tmp[4];
                    std::memcpy(tmp, &pixelbuf[index], 4);
                    tmp[c] = 0;
                    std::memcpy(&pixelbuf[index], tmp, 4);
                }
                ++index;
                --count;
            }
            zero ^= 1;
        } else {
            while (count > 0 && index < pixel_count) {
                int32_t k = tb.bit_length[a < (uint32_t)(kGolombNCount * 2 * 128) ? a : 0][n];
                uint32_t t = Fetch32(bit_pool, bit_pool_len, bit_pool_index) >> bit_pos;
                int32_t bit_count;
                int32_t b;
                int32_t v;
                int32_t sign;
                if (t != 0) {
                    b = tb.leading_zero[(size_t)t & (kLeadingZeroSize - 1)];
                    bit_count = b;
                    while (b == 0) {
                        bit_count += kLeadingZeroBits;
                        bit_pos += kLeadingZeroBits;
                        bit_pool_index += (size_t)bit_pos >> 3;
                        bit_pos &= 7;
                        t = Fetch32(bit_pool, bit_pool_len, bit_pool_index) >> bit_pos;
                        b = tb.leading_zero[(size_t)t & (kLeadingZeroSize - 1)];
                        bit_count += b;
                    }
                    bit_count -= 1;
                } else {
                    bit_pool_index += 5;
                    bit_count = (int32_t)bit_pool[bit_pool_index - 1];
                    bit_pos = 0;
                    t = Fetch32(bit_pool, bit_pool_len, bit_pool_index);
                    b = 0;
                }
                v = (bit_count << k) + (int32_t)((t >> b) & (uint32_t)((1 << k) - 1));
                sign = (v & 1) - 1;
                v >>= 1;
                a += (uint32_t)v;
                int32_t val = (int32_t)((uint32_t)v ^ (uint32_t)sign) + sign + 1;
                unsigned char byte = (unsigned char)(val & 0xFF);
                if (is_first) {
                    pixelbuf[index] = 0;  // is_first 时其余通道随后由 c=1..3 覆盖
                }
                {
                    unsigned char tmp[4];
                    std::memcpy(tmp, &pixelbuf[index], 4);
                    tmp[c] = byte;
                    std::memcpy(&pixelbuf[index], tmp, 4);
                }
                ++index;
                bit_pos += b + k;
                bit_pool_index += (size_t)bit_pos >> 3;
                bit_pos &= 7;
                if (n == 0) {
                    n = kGolombNCount - 1;
                    a >>= 1;
                } else {
                    --n;
                }
                --count;
            }
            zero ^= 1;
        }
    }
    return true;
}

// --------------------------------------------------------------- TLG6 行解码
const int kTlg6BlockW = 8;
const int kTlg6BlockH = 8;

void DecodeLine(const uint32_t *prevline, uint32_t *curline, uint32_t width,
                size_t start_block, size_t block_limit,
                const unsigned char *filter_types, size_t skipblockbytes,
                const uint32_t *inp, size_t inp_pos, uint32_t initialp,
                int oddskip, bool dir, size_t inp_len) {
    uint32_t p, up;
    int step;
    size_t prevline_pos = 0, curline_pos = 0;
    if (start_block != 0) {
        prevline_pos += start_block * kTlg6BlockW;
        curline_pos += start_block * kTlg6BlockW;
        p = curline[curline_pos - 1];
        up = prevline[prevline_pos - 1];
    } else {
        p = initialp;
        up = initialp;
    }
    inp_pos += skipblockbytes * start_block;
    step = dir ? 1 : -1;
    for (size_t i = start_block; i < block_limit; ++i) {
        int w = (int)std::min<size_t>((size_t)width - i * kTlg6BlockW, kTlg6BlockW);
        int ww = w;
        if (step == -1) inp_pos += (size_t)(ww - 1);
        if (i & 1) inp_pos = (size_t)((int64_t)inp_pos + (int64_t)oddskip * ww);
        for (;;) {
            uint32_t inpt = (inp_pos < inp_len) ? inp[inp_pos] : 0;
            uint8_t ia = (uint8_t)((inpt >> 24) & 0xFF);
            uint8_t ir = (uint8_t)((inpt >> 16) & 0xFF);
            uint8_t ig = (uint8_t)((inpt >> 8) & 0xFF);
            uint8_t ib = (uint8_t)(inpt & 0xFF);
            uint32_t u = prevline[prevline_pos];
            switch (filter_types[i] & 0x1f) {
                case 0: p = Med(p, u, up, CalV(ib, ig, ir, ia)); break;
                case 1: p = Avg(p, u, CalV(ib, ig, ir, ia)); break;
                case 2: p = Med(p, u, up, CalV((uint8_t)(ib + ig), ig, (uint8_t)(ir + ig), ia)); break;
                case 3: p = Avg(p, u, CalV((uint8_t)(ib + ig), ig, (uint8_t)(ir + ig), ia)); break;
                case 4: p = Med(p, u, up, CalV(ib, (uint8_t)(ig + ib), (uint8_t)(ir + ib + ig), ia)); break;
                case 5: p = Avg(p, u, CalV(ib, (uint8_t)(ig + ib), (uint8_t)(ir + ib + ig), ia)); break;
                case 6: p = Med(p, u, up, CalV((uint8_t)(ib + ir + ig), (uint8_t)(ig + ir), ir, ia)); break;
                case 7: p = Avg(p, u, CalV((uint8_t)(ib + ir + ig), (uint8_t)(ig + ir), ir, ia)); break;
                case 8:
                    p = Med(p, u, up, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ib + ir),
                                           (uint8_t)(ir + ib + ir + ig), ia));
                    break;
                case 9:
                    p = Avg(p, u, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ib + ir),
                                       (uint8_t)(ir + ib + ir + ig), ia));
                    break;
                case 10: p = Med(p, u, up, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ib + ir), ir, ia)); break;
                case 11: p = Avg(p, u, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ib + ir), ir, ia)); break;
                case 12: p = Med(p, u, up, CalV((uint8_t)(ib + ig), ig, ir, ia)); break;
                case 13: p = Avg(p, u, CalV((uint8_t)(ib + ig), ig, ir, ia)); break;
                case 14: p = Med(p, u, up, CalV(ib, (uint8_t)(ig + ib), ir, ia)); break;
                case 15: p = Avg(p, u, CalV(ib, (uint8_t)(ig + ib), ir, ia)); break;
                case 16: p = Med(p, u, up, CalV(ib, ig, (uint8_t)(ir + ig), ia)); break;
                case 17: p = Avg(p, u, CalV(ib, ig, (uint8_t)(ir + ig), ia)); break;
                case 18:
                    p = Med(p, u, up, CalV((uint8_t)(ib + ig + ir + ib), (uint8_t)(ig + ir + ib),
                                           (uint8_t)(ir + ib), ia));
                    break;
                case 19:
                    p = Avg(p, u, CalV((uint8_t)(ib + ig + ir + ib), (uint8_t)(ig + ir + ib),
                                       (uint8_t)(ir + ib), ia));
                    break;
                case 20: p = Med(p, u, up, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ir), ir, ia)); break;
                case 21: p = Avg(p, u, CalV((uint8_t)(ib + ir), (uint8_t)(ig + ir), ir, ia)); break;
                case 22: p = Med(p, u, up, CalV(ib, (uint8_t)(ig + ib), (uint8_t)(ir + ib), ia)); break;
                case 23: p = Avg(p, u, CalV(ib, (uint8_t)(ig + ib), (uint8_t)(ir + ib), ia)); break;
                case 24: p = Med(p, u, up, CalV(ib, (uint8_t)(ig + ir + ib), (uint8_t)(ir + ib), ia)); break;
                case 25: p = Avg(p, u, CalV(ib, (uint8_t)(ig + ir + ib), (uint8_t)(ir + ib), ia)); break;
                case 26:
                    p = Med(p, u, up, CalV((uint8_t)(ib + ig), (uint8_t)(ig + ir + ib + ig),
                                           (uint8_t)(ir + ib + ig), ia));
                    break;
                case 27:
                    p = Avg(p, u, CalV((uint8_t)(ib + ig), (uint8_t)(ig + ir + ib + ig),
                                       (uint8_t)(ir + ib + ig), ia));
                    break;
                case 28:
                    p = Med(p, u, up, CalV((uint8_t)(ib + ig + ir), (uint8_t)(ig + ir),
                                           (uint8_t)(ir + ib + ig + ir), ia));
                    break;
                case 29:
                    p = Avg(p, u, CalV((uint8_t)(ib + ig + ir), (uint8_t)(ig + ir),
                                       (uint8_t)(ir + ib + ig + ir), ia));
                    break;
                case 30: p = Med(p, u, up, CalV(ib, (uint8_t)(ig + (ib << 1)), (uint8_t)(ir + (ib << 1)), ia)); break;
                default: p = Avg(p, u, CalV(ib, (uint8_t)(ig + (ib << 1)), (uint8_t)(ir + (ib << 1)), ia)); break;
            }
            up = u;
            curline[curline_pos] = p;
            ++curline_pos;
            ++prevline_pos;
            inp_pos = (size_t)((int64_t)inp_pos + step);
            --w;
            if (w == 0) break;
        }
        if (step == 1) {
            inp_pos += (size_t)(skipblockbytes - (size_t)ww);
        } else {
            inp_pos += skipblockbytes + 1;
        }
        if (i & 1) inp_pos = (size_t)((int64_t)inp_pos - (int64_t)oddskip * ww);
    }
}

// ---------------------------------------------------------------- 各版本解码
bool DecodeTlg5(Reader &r, std::vector<unsigned char> &rgba, int *ow, int *oh,
                std::string *err) {
    unsigned char colors = 0;
    uint32_t width = 0, height = 0, blockheight = 0;
    if (!r.U8(colors) || !r.U32(width) || !r.U32(height) || !r.U32(blockheight)) {
        *err = "tlg5-header";
        return false;
    }
    if (colors != 3 && colors != 4 && colors != 1) {
        *err = "tlg5-colors=" + std::to_string((int)colors);
        return false;
    }
    if (width == 0 || height == 0 || blockheight == 0 || width > 16384 || height > 16384) {
        *err = "tlg5-size";
        return false;
    }
    uint32_t blockcount = ((height - 1) / blockheight) + 1;
    r.Skip((size_t)blockcount * 4);

    const size_t stride = (size_t)width * colors;
    std::vector<unsigned char> output((size_t)width * height * colors, 0);
    unsigned char text[4096];
    std::memset(text, 0, sizeof(text));
    size_t r_pos = 0;

    std::vector<unsigned char> inbuf((size_t)blockheight * width + 64);
    std::vector<std::vector<unsigned char>> outbuf(
        colors, std::vector<unsigned char>((size_t)blockheight * width + 64, 0));

    std::vector<unsigned char> prevline;
    for (uint32_t y_blk = 0; y_blk < height; y_blk += blockheight) {
        for (int c = 0; c < colors; ++c) {
            unsigned char mark = 0;
            uint32_t size = 0;
            if (!r.U8(mark) || !r.U32(size)) {
                *err = "tlg5-block-header";
                return false;
            }
            if (size > inbuf.size()) {
                *err = "tlg5-block-size";
                return false;
            }
            if (mark == 0) {
                if (!r.Bytes(inbuf.data(), size)) {
                    *err = "tlg5-block-data";
                    return false;
                }
                r_pos = SlideDecompress(outbuf[c].data(), outbuf[c].size(), inbuf.data(),
                                        size, text, r_pos);
            } else {
                if (!r.Bytes(outbuf[c].data(), size)) {
                    *err = "tlg5-raw-block";
                    return false;
                }
            }
        }
        uint32_t y_lim = std::min<uint32_t>(y_blk + blockheight, height);
        std::vector<const unsigned char *> src(colors);
        for (uint32_t c = 0; c < colors; ++c) src[c] = outbuf[c].data();
        for (uint32_t y = y_blk; y < y_lim; ++y) {
            unsigned char *cur = &output[(size_t)y * stride];
            const unsigned char *up = prevline.empty() ? nullptr : prevline.data();
            unsigned char pb = 0, pg = 0, pr = 0, pa = 0;
            for (uint32_t x = 0; x < width; ++x) {
                if (colors >= 3) {
                    // 先还原相邻色差，再做行内前缀和，最后叠加上一行
                    pb = (unsigned char)(pb + (unsigned char)(src[0][x] + src[1][x]));
                    pg = (unsigned char)(pg + src[1][x]);
                    pr = (unsigned char)(pr + (unsigned char)(src[2][x] + src[1][x]));
                    if (up) {
                        cur[x * colors + 0] = (unsigned char)(pb + up[x * colors + 0]);
                        cur[x * colors + 1] = (unsigned char)(pg + up[x * colors + 1]);
                        cur[x * colors + 2] = (unsigned char)(pr + up[x * colors + 2]);
                    } else {
                        cur[x * colors + 0] = pb;
                        cur[x * colors + 1] = pg;
                        cur[x * colors + 2] = pr;
                    }
                    if (colors == 4) {
                        pa = (unsigned char)(pa + src[3][x]);
                        cur[x * colors + 3] = up ? (unsigned char)(pa + up[x * colors + 3]) : pa;
                    }
                } else {
                    pb = (unsigned char)(pb + src[0][x]);
                    cur[x] = up ? (unsigned char)(pb + up[x]) : pb;
                }
            }
            for (uint32_t c = 0; c < colors; ++c) src[c] += width;
            prevline.assign(cur, cur + stride);
        }
    }

    rgba.assign((size_t)width * height * 4, 255);
    for (size_t i = 0, np = (size_t)width * height; i < np; ++i) {
        if (colors == 1) {
            unsigned char v = output[i];
            rgba[i * 4 + 0] = v;
            rgba[i * 4 + 1] = v;
            rgba[i * 4 + 2] = v;
            rgba[i * 4 + 3] = 255;
        } else {
            rgba[i * 4 + 0] = output[i * colors + 2];  // R
            rgba[i * 4 + 1] = output[i * colors + 1];  // G
            rgba[i * 4 + 2] = output[i * colors + 0];  // B
            rgba[i * 4 + 3] = (colors == 4) ? output[i * colors + 3] : 255;
        }
    }
    *ow = (int)width;
    *oh = (int)height;
    return true;
}

bool DecodeTlg6(Reader &r, std::vector<unsigned char> &rgba, int *ow, int *oh,
                std::string *err) {
    unsigned char hdr[4];
    if (!r.Bytes(hdr, 4)) { *err = "tlg6-header"; return false; }
    unsigned char colors = hdr[0];
    if (colors != 3 && colors != 4 && colors != 1) {
        *err = "tlg6-colors=" + std::to_string((int)colors);
        return false;
    }
    if (hdr[1] != 0 || hdr[2] != 0 || hdr[3] != 0) {
        *err = "tlg6-flags";
        return false;
    }
    uint32_t width = 0, height = 0, max_bit_length = 0;
    if (!r.U32(width) || !r.U32(height) || !r.U32(max_bit_length)) {
        *err = "tlg6-dims";
        return false;
    }
    if (width == 0 || height == 0 || width > 16384 || height > 16384) {
        *err = "tlg6-size";
        return false;
    }
    const uint32_t x_block_count = (width - 1) / kTlg6BlockW + 1;
    const uint32_t y_block_count = (height - 1) / kTlg6BlockH + 1;
    const uint32_t main_count = width / kTlg6BlockW;
    const uint32_t fraction = width - main_count * kTlg6BlockW;

    std::vector<unsigned char> bit_pool((size_t)max_bit_length / 8 + 16, 0);
    std::vector<uint32_t> pixelbuf((size_t)width * kTlg6BlockH + 8, 0);
    std::vector<unsigned char> filter_types((size_t)x_block_count * y_block_count + 16, 0);
    unsigned char lzss_text[4096];
    {
        size_t p = 0;
        for (int i = 0; i < 0x20; ++i) {
            for (int j = 0; j < 0x10; ++j) {
                lzss_text[p++] = (unsigned char)i;
                lzss_text[p++] = (unsigned char)i;
                lzss_text[p++] = (unsigned char)i;
                lzss_text[p++] = (unsigned char)i;
                lzss_text[p++] = (unsigned char)j;
                lzss_text[p++] = (unsigned char)j;
                lzss_text[p++] = (unsigned char)j;
                lzss_text[p++] = (unsigned char)j;
            }
        }
    }
    {
        uint32_t inbuf_size = 0;
        if (!r.U32(inbuf_size)) { *err = "tlg6-ftbl-size"; return false; }
        if (inbuf_size > r.n - r.pos) { *err = "tlg6-ftbl-trunc"; return false; }
        std::vector<unsigned char> inbuf(inbuf_size);
        if (!r.Bytes(inbuf.data(), inbuf_size)) { *err = "tlg6-ftbl"; return false; }
        SlideDecompress(filter_types.data(), filter_types.size(), inbuf.data(), inbuf_size,
                        lzss_text, 0);
    }

    const uint32_t zero = (colors == 3) ? 0xff000000u : 0u;
    std::vector<uint32_t> prevline((size_t)width, zero);
    std::vector<uint32_t> curline((size_t)width, 0);
    std::vector<uint32_t> outbuf((size_t)width * height, 0);

    for (uint32_t y = 0; y < height; y += kTlg6BlockH) {
        uint32_t y_lim = std::min<uint32_t>(y + kTlg6BlockH, height);
        size_t pixel_count = (size_t)(y_lim - y) * width;
        for (int c = 0; c < colors; ++c) {
            uint32_t bit_length = 0;
            if (!r.U32(bit_length)) { *err = "tlg6-plane-header"; return false; }
            uint32_t method = (bit_length >> 30) & 3;
            bit_length &= 0x3fffffffu;
            size_t byte_length = ((size_t)bit_length + 7) / 8;
            if (method != 0) {
                *err = "tlg6-method=" + std::to_string((int)method);
                return false;
            }
            if (byte_length > bit_pool.size()) {
                *err = "tlg6-bitpool";
                return false;
            }
            std::fill(bit_pool.begin(), bit_pool.end(), 0);
            if (!r.Bytes(bit_pool.data(), byte_length)) { *err = "tlg6-plane-data"; return false; }
            DecodeGolombValues(pixelbuf.data(), pixel_count, bit_pool.data(), bit_pool.size(),
                               c == 0 && colors != 1, c);
        }
        const unsigned char *ft = &filter_types[(size_t)(y / kTlg6BlockH) * x_block_count];
        size_t skip_bytes = (size_t)(y_lim - y) * kTlg6BlockW;
        for (uint32_t yy = y; yy < y_lim; ++yy) {
            uint32_t *cur = &outbuf[(size_t)yy * width];
            bool dir = (((yy & 1) ^ 1) != 0);
            int oddskip = (int)((int64_t)(y_lim - yy - 1) - (int64_t)(yy - y));
            if (main_count != 0) {
                size_t start = (size_t)kTlg6BlockW * (yy - y);
                DecodeLine(prevline.data(), cur, width, 0, main_count, ft, skip_bytes,
                           pixelbuf.data(), start, zero, oddskip, dir, pixelbuf.size());
            }
            if (main_count != x_block_count) {
                size_t ww = std::min<size_t>((size_t)kTlg6BlockW, (size_t)fraction);
                size_t start = ww * (yy - y);
                DecodeLine(prevline.data(), cur, width, main_count, x_block_count, ft,
                           skip_bytes, pixelbuf.data(), start, zero, oddskip, dir,
                           pixelbuf.size());
            }
            std::memcpy(prevline.data(), cur, (size_t)width * sizeof(uint32_t));
        }
    }

    rgba.assign((size_t)width * height * 4, 255);
    for (size_t i = 0, np = (size_t)width * height; i < np; ++i) {
        uint32_t p = outbuf[i];
        unsigned char b = (unsigned char)(p & 0xFF);
        unsigned char g = (unsigned char)((p >> 8) & 0xFF);
        unsigned char rr = (unsigned char)((p >> 16) & 0xFF);
        unsigned char a = (unsigned char)((p >> 24) & 0xFF);
        rgba[i * 4 + 0] = rr;
        rgba[i * 4 + 1] = g;
        rgba[i * 4 + 2] = b;
        rgba[i * 4 + 3] = (colors == 4) ? a : 255;
    }
    *ow = (int)width;
    *oh = (int)height;
    return true;
}

// 读 11 字节魔数并在当前位置分派（r.pos 指向魔数之后）。
bool DecodeInternal(Reader &r, const std::vector<unsigned char> &buf, size_t image_start,
                    std::vector<unsigned char> &rgba, int *w, int *h, std::string *err) {
    std::vector<unsigned char> local;
    const std::vector<unsigned char> *src = &buf;
    size_t base = 0;
    unsigned char mark[11];
    if (!r.Bytes(mark, 11)) { *err = "short"; return false; }
    bool tlg5 = std::memcmp(mark, "TLG5.0\x00raw\x1a", 11) == 0;
    bool tlg6 = std::memcmp(mark, "TLG6.0\x00raw\x1a", 11) == 0;
    bool x5 = std::memcmp(mark, "XXXYYY\x00raw\x1a", 11) == 0;
    bool x6 = std::memcmp(mark, "XXXZZZ\x00raw\x1a", 11) == 0;
    bool xj = std::memcmp(mark, "JKMXE8\x00raw\x1a", 11) == 0;
    if (!tlg5 && !tlg6 && !x5 && !x6 && !xj) { *err = "bad-magic"; return false; }

    if (x5 || x6 || xj) {
        // 单字节 XOR 混淆：只翻转指定偏移上的一个字节。
        local = buf;
        if (x5) {
            if (image_start + 0xC < local.size()) local[image_start + 0xC] ^= 0xAB;
            if (image_start + 0x10 < local.size()) local[image_start + 0x10] ^= 0xAC;
            tlg5 = true;
        } else if (x6) {
            if (image_start + 0xF < local.size()) local[image_start + 0xF] ^= 0xAB;
            if (image_start + 0x13 < local.size()) local[image_start + 0x13] ^= 0xAC;
            tlg6 = true;
        } else {
            if (image_start + 0xC < local.size()) local[image_start + 0xC] ^= 0x1A;
            if (image_start + 0x10 < local.size()) local[image_start + 0x10] ^= 0x1C;
            tlg5 = true;
        }
        src = &local;
        base = image_start;
    }
    Reader rr;
    rr.p = src->data();
    rr.n = src->size();
    // 魔数已经读过，数据从当前位置继续（XOR 变体要从 image_start 重新起算）
    rr.pos = (src == &buf) ? r.pos : (image_start + 11);
    return tlg5 ? DecodeTlg5(rr, rgba, w, h, err) : DecodeTlg6(rr, rgba, w, h, err);
}

}  // namespace

bool TlgIsTlg(const unsigned char *data, size_t size) {
    if (!data || size < 11) return false;
    static const char *kMarks[] = {"TLG0.0\x00sds\x1a", "TLG5.0\x00raw\x1a",
                                   "TLG6.0\x00raw\x1a", "XXXYYY\x00raw\x1a",
                                   "XXXZZZ\x00raw\x1a", "JKMXE8\x00raw\x1a"};
    for (const char *m : kMarks)
        if (std::memcmp(data, m, 11) == 0) return true;
    return false;
}

bool TlgDecode(const std::vector<unsigned char> &in, std::vector<unsigned char> &rgba,
               int *w, int *h, std::string *err) {
    Reader r;
    r.p = in.data();
    r.n = in.size();
    unsigned char mark[11];
    if (!r.Bytes(mark, 11)) { *err = "short"; return false; }

    if (std::memcmp(mark, "TLG0.0\x00sds\x1a", 11) == 0) {
        // sds 容器：u32 原始长度，然后是内嵌的 TLG5/TLG6 流。
        uint32_t rawlen = 0;
        if (!r.U32(rawlen)) { *err = "tlg0-len"; return false; }
        size_t image_start = r.pos;
        Reader inner;
        inner.p = in.data();
        inner.n = in.size();
        inner.pos = image_start;
        // （多图层 TLG0 只取第一层：gal 的立绘/背景都是单层，分层图极少见）
        return DecodeInternal(inner, in, image_start, rgba, w, h, err);
    }
    r.Seek(0);
    return DecodeInternal(r, in, 0, rgba, w, h, err);
}
