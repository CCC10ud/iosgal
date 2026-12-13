// HostStreams.cpp — Milestone 1a / 2b：官方 TJS2 四个流工厂的 GalBox 实现
//
// 把 TJS::TJSCreate{Text,Binary}StreamFor{Read,Write} 接到
//   galbox::XP3Archive（游戏包内文件，含目录/分卷模式）
//   + Documents（散文件、存档，可写）
//   + app bundle（只读资源）
//
// 设计要点：
//  - 不修改官方源码，只在 Install() 时覆盖 tjs.h:192-199 的 4 个全局函数指针。
//  - 文本流做编码探测（UTF-8 / UTF-16LE BOM / Shift-JIS via iconv），
//    统一转成 tjs_char(wchar_t, 4B) 交给 TJS2；写回流统一 UTF-8。
//    M2b：优先 CP932 再 SHIFT_JIS —— 官方 KAG3 用了 0x8160(～)/0x817C(－)
//    等 CP932 扩展码位，严格 SHIFT_JIS 会映射成不同的 Unicode 码点。
//  - M2b：实现 Storages 自动路径（后加优先）。官方系统脚本用短文件名取文件，
//    没有 autoPath 就根本找不到。解析不到时不再依赖 XP3Archive::read() 的
//    basename 宽松回退，否则「autoPath 生效」是假象。
//  - 文件不存在时返回"空流"而不是 NULL：官方 Array.load 不做空指针检查。
//  - 纯 C++14 / POSIX，不依赖 Foundation，因此同一个 .o 可同时用于
//    macOS 自测和 iOS arm64 app（app 侧已有 XP3Archive.o，勿重复打包）。

#include "HostInterface.hpp"
#include <cstdio>

#include "tjsCommHead.h"   // 已包含 tjs.h，并提供官方平台配置
#include "XP3Archive.hpp"

#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
#include <iconv.h>
#include <sys/stat.h>

namespace {
// M76 兜底开关，见 HostInterface.hpp。默认开：iOS 端导入的都是真包。
bool gUniqueBasenameFallback = true;

using TJS::tjs_char;
using TJS::tjs_uint;
using TJS::tjs_uint64;
using TJS::tjs_int64;
using TJS::tjs_int;
using TJS::ttstr;

galbox::XP3Archive* gArchive = nullptr;
std::string gStorageRoot;
std::string gBundleRoot;
// M50：兼容模式。第三方游戏自带的 system/ 是它自己的 KAG 实现（或 polyfill），
// 依赖一整套我们没有的原生类（Window/Bitmap/MenuItem…）。启动器的策略是
// **统一运行时**：system/ 与 system_polyfill/ 一律走内置骨架，游戏的 system
// 不参与。剧本、图片、音频、Config.tjs 仍然是游戏的。
bool gIgnoreGameSystem = false;

// 运行时自己拥有的文件：游戏的这三类一律不参与。
// startup.tjs 也要接管 —— 它第一句通常就是 execStorage 游戏的 system_polyfill，
// 留着它等于留着游戏的整条初始化链。
static bool IsSystemPath(const std::string& n) {
    if (n.size() == 11) {
        static const char kStartup[] = "startup.tjs";
        bool same = true;
        for (size_t i = 0; i < 11; ++i) {
            char c = n[i];
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            if (c != kStartup[i]) { same = false; break; }
        }
        if (same) return true;
    }
    return n.compare(0, 7, "system/") == 0 ||
           n.compare(0, 16, "system_polyfill/") == 0;
}
// M53：per-game 隔离。存档 / 已读 / 设置原来全落在 storageRoot 根目录，
// 换个游戏就互相覆盖 —— 启动器里这是硬伤（玩家装十个 gal，只有一个的存档）。
// 开隔离后这些文件落到 storageRoot/games/<key>/，游戏之间互不可见。
// 骨架（system/）不隔离：那是播放器自己的，所有游戏共用一份。
std::string gGameKey;

static bool IsSafeKeyChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

static std::string ScopedName(const std::string& n) {
    if (gGameKey.empty()) return n;
    if (IsSystemPath(n)) return n;
    return "games/" + gGameKey + "/" + n;
}

bool gInstalled = false;
unsigned int gReadCount = 0;
unsigned int gWriteCount = 0;

// M2b：Storages.addAutoPath 的路径表（后加优先）与解析诊断。
std::vector<std::string> gAutoPaths;
unsigned int gAutoPathHits = 0;
std::string gLastResolvedPath;
// 文本解码诊断：字符串字面量都是静态存储期，可直接经纯 C 边界返回。
const char* gLastTextEncoding = "none";
unsigned int gShiftJisReads = 0;

typedef TJS::iTJSTextReadStream*  (*TextReadFactory)(const ttstr&, const ttstr&);
typedef TJS::iTJSTextWriteStream* (*TextWriteFactory)(const ttstr&, const ttstr&);
typedef TJS::tTJSBinaryStream*    (*BinaryReadFactory)(const ttstr&, const ttstr&);
typedef TJS::tTJSBinaryStream*    (*BinaryWriteFactory)(const ttstr&, const ttstr&);

TextReadFactory   gOrigTextRead   = nullptr;
TextWriteFactory  gOrigTextWrite  = nullptr;
BinaryReadFactory gOrigBinaryRead = nullptr;
BinaryWriteFactory gOrigBinaryWrite = nullptr;

// ---------------------------------------------------------------------------
// 文本编码（tjs_char = wchar_t = UTF-32 on macOS/iOS）
// ---------------------------------------------------------------------------
std::string WideToUtf8(const wchar_t* s) {
    std::string out;
    if (!s) return out;
    while (*s) {
        uint32_t cp = static_cast<uint32_t>(*s++);
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

bool ScanUtf8(const uint8_t* p, size_t n, std::wstring* out) {
    std::wstring w;
    size_t i = 0;
    while (i < n) {
        uint8_t c = p[i];
        uint32_t cp = 0;
        int extra = 0;
        if (c < 0x80) { cp = c; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
        else return false;
        ++i;
        for (int k = 0; k < extra; ++k) {
            if (i >= n || (p[i] & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (p[i] & 0x3F);
            ++i;
        }
        if (cp > 0x10FFFF) return false;
        w.push_back(static_cast<wchar_t>(cp));
    }
    if (out) out->swap(w);
    return true;
}

std::wstring Utf16LEToWide(const uint8_t* p, size_t n) {
    std::wstring out;
    for (size_t i = 0; i + 1 < n; i += 2) {
        uint32_t u = static_cast<uint32_t>(p[i]) | (static_cast<uint32_t>(p[i + 1]) << 8);
        if (u >= 0xD800 && u <= 0xDBFF && i + 3 < n) {
            uint32_t lo = static_cast<uint32_t>(p[i + 2]) | (static_cast<uint32_t>(p[i + 3]) << 8);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                out.push_back(static_cast<wchar_t>(0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00)));
                i += 2;
                continue;
            }
        }
        out.push_back(static_cast<wchar_t>(u));
    }
    return out;
}

bool IconvToWide(const char* encoding, const std::vector<uint8_t>& data, std::wstring& out) {
    iconv_t cd = iconv_open("UTF-32LE", encoding);
    if (cd == (iconv_t)-1) return false;
    std::vector<char> tmp(data.size() * 4 + 16, 0);
    char* inbuf = reinterpret_cast<char*>(const_cast<uint8_t*>(data.data()));
    size_t inleft = data.size();
    char* outbuf = tmp.data();
    size_t outleft = tmp.size();
    size_t r = iconv(cd, &inbuf, &inleft, &outbuf, &outleft);
    iconv_close(cd);
    if (r == static_cast<size_t>(-1) || inleft != 0) return false;
    size_t produced = tmp.size() - outleft;
    out.assign(reinterpret_cast<const wchar_t*>(tmp.data()), produced / sizeof(wchar_t));
    if (!out.empty() && static_cast<uint32_t>(out[0]) == 0xFEFFu) out.erase(out.begin());
    return true;
}

// 官方 KAG3 与商业游戏脚本是 Shift-JIS（CP932 超集）。不同平台的 libiconv
// 对编码名支持不一，且严格 SHIFT_JIS 会把 0x8160 映射成 U+301C 而不是
// 官方文本实际使用的 U+FF5E。因此按 CP932 → SHIFT_JIS → SHIFT-JIS → SJIS
// 依次尝试，第一个能完整消费输入（inleft==0）的即为结果。
bool DecodeShiftJis(const std::vector<uint8_t>& d, std::wstring& out,
                    const char** usedName) {
    static const char* const kNames[] = {"CP932", "SHIFT_JIS", "SHIFT-JIS", "SJIS"};
    for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); ++i) {
        std::wstring w;
        if (IconvToWide(kNames[i], d, w) && !w.empty()) {
            out.swap(w);
            *usedName = kNames[i];
            return true;
        }
    }
    return false;
}

std::wstring DecodeText(const std::vector<uint8_t>& d) {
    if (d.empty()) { gLastTextEncoding = "empty"; return std::wstring(); }
    if (d.size() >= 3 && d[0] == 0xEF && d[1] == 0xBB && d[2] == 0xBF) {
        std::wstring w;
        if (ScanUtf8(d.data() + 3, d.size() - 3, &w)) {
            gLastTextEncoding = "utf-8-bom";
            return w;
        }
    }
    if (d.size() >= 2 && d[0] == 0xFF && d[1] == 0xFE) {
        gLastTextEncoding = "utf-16le";
        return Utf16LEToWide(d.data() + 2, d.size() - 2);
    }
    // M69：无 BOM 的 UTF-16LE。真包里多数带 BOM，但不是全都带；而 UTF-16LE
    // 的日文/ASCII 混排有个稳定的指纹 —— **奇数位**大量 0x00。CP932 文本
    // 里几乎不可能出现 NUL（脚本是纯文本），所以这个判据不会误伤。
    if (d.size() >= 4) {
        size_t pairs = d.size() / 2, zeros = 0;
        for (size_t i = 1; i < pairs * 2; i += 2)
            if (d[i] == 0x00) ++zeros;
        if (pairs > 0 && zeros * 10 >= pairs * 3) {   // >= 30%
            gLastTextEncoding = "utf-16le-nobom";
            return Utf16LEToWide(d.data(), d.size());
        }
    }
    std::wstring w;
    if (ScanUtf8(d.data(), d.size(), &w)) {
        gLastTextEncoding = "utf-8";
        return w;
    }
    const char* used = nullptr;
    if (DecodeShiftJis(d, w, &used)) {
        gLastTextEncoding = (used && std::strcmp(used, "CP932") == 0)
                          ? "cp932" : "shift_jis";
        ++gShiftJisReads;
        return w;
    }
    // 兜底必须被诊断出来：逐字节 latin-1 也能让注释/字符串语法过关，
    // 但日文全变成乱码，不能算「解码成功」。
    gLastTextEncoding = "latin1-fallback";
    w.clear();
    for (uint8_t b : d) w.push_back(static_cast<wchar_t>(b));
    return w;
}

// ---------------------------------------------------------------------------
// 逻辑路径 → 实际字节
// ---------------------------------------------------------------------------
std::string Normalize(const std::string& s) {
    std::string r;
    for (char c : s) r.push_back(c == '\\' ? '/' : c);
    while (r.size() >= 2 && r[0] == '.' && r[1] == '/') r.erase(0, 2);
    while (!r.empty() && r[0] == '/') r.erase(0, 1);
    return r;
}

// ---------------------------------------------------------------------------
// M2b：Storages 自动路径（官方 kag3/template/system/Initialize.tjs 的第一批动作）
// ---------------------------------------------------------------------------
std::string AsciiLower(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

// 官方 addAutoPath 既传普通目录 "system/"，也传 "data.xp3>" 这种归档前缀。
// GalBox 暂不支持在 .xp3 内部再套一层路径，只去掉结尾的 '>'，其余照常当作
// 目录前缀处理（找不到就是找不到，绝不静默改成别的路径）。
std::string NormalizeAutoPath(const std::string& p) {
    std::string s = Normalize(p);
    while (!s.empty() && s[s.size() - 1] == '>') s.erase(s.size() - 1);
    while (!s.empty() && s[s.size() - 1] == '/') s.erase(s.size() - 1);
    if (s.empty()) return s;
    s += "/";
    return s;
}

// 严格精确匹配：故意不用 XP3Archive::find()，它带 basename 宽松回退，
// 会把 "bogus/Utils.tjs" 也判成存在，使 autoPath 看起来生效其实是假象。
// M75：system/ 下的脚本「骨架优先，缺了借游戏的」。
// M50 的策略是 system/ 一律只认内置 bundle —— 这条挡住了游戏那份给原版
// Kirikiri 用的 Initialize 链（我们要的效果），但连带把游戏自己加的系统
// 脚本也挡死了：真包 Initialize 里 exec 的 exroll.tjs / sysscn/*.tjs 根本
// 不在我们的骨架里，于是整条链停在 "script not found"。
//
// 规则改成：内置 bundle 有同名文件就用内置的（骨架永远不会被游戏覆盖），
// bundle 没有才回落到游戏包里的那份（游戏自己加的东西能用）。
// BundleFirst 判断「这份是不是骨架自己的」。
// M82：system/ 脚本的优先级开关。默认保持旧的「骨架优先」，
// 真包场景打开后变成「游戏包优先，骨架兜底」。
static bool gGameSystemFirst = false;
static bool BundleHas(const std::string& n) {
    if (gBundleRoot.empty()) return false;
    struct stat st;
    return stat((gBundleRoot + "/" + n).c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool ExistsRaw(const std::string& n) {
    if (n.empty()) return false;
    const std::string key = AsciiLower(n);
    const bool sysPath = gIgnoreGameSystem && IsSystemPath(n);
    // 骨架自己的文件：只在 bundle 里找，游戏那份不参与。
    if (sysPath && BundleHas(n) && !gGameSystemFirst) {
        return true;
    }
    const bool sysOnly = false;   // M75：上面已经单独处理了「骨架自有」
    if (gArchive && gArchive->isOpen()) {
        for (const auto& e : gArchive->entries()) {
            if (e.lowerName == key) return true;
        }
    }
    // M53：本游戏的私有目录优先于公共根目录。
    if (!gGameKey.empty() && !sysOnly && !gStorageRoot.empty()) {
        struct stat st;
        const std::string scoped = gStorageRoot + "/" + ScopedName(n);
        if (stat(scoped.c_str(), &st) == 0 && S_ISREG(st.st_mode)) return true;
    }
    const std::string* roots[2] = { &gStorageRoot, &gBundleRoot };
    for (const std::string* root : roots) {
        if (root->empty()) continue;
        struct stat st;
        if (stat((*root + "/" + n).c_str(), &st) == 0 && S_ISREG(st.st_mode))
            return true;
    }
    return false;
}

// 返回解析后的实际路径；找不到返回空串。countHit 只给真正的「读」计数，
// isExistentStorage / getPlacedPath 的探测不应伪造命中次数。
std::string ResolveStorage(const std::string& logical, bool countHit) {
    std::string n = Normalize(logical);
    if (n.empty()) return std::string();
    if (ExistsRaw(n)) return n;
    // 官方语义：后加入的 autoPath 优先，所以逆序遍历。
    for (auto it = gAutoPaths.rbegin(); it != gAutoPaths.rend(); ++it) {
        std::string cand = *it + n;
        if (ExistsRaw(cand)) {
            if (countHit) {
                ++gAutoPathHits;
                gLastResolvedPath = cand;
            }
            return cand;
        }
    }
    // M76：最后一道兜底 —— 按文件名在整包里找，**唯一命中才用**。
    //
    // 真包常常这么要脚本：KAGLoadScript("exroll.tjs")，裸名。文件其实在
    // sysscn/exroll.tjs，靠的是游戏自己那份 Initialize 里的 addAutoPath。
    // 我们用的是骨架 Initialize，那份路径表不存在，于是整条链停在
    // "script not found via autoPath: exroll.tjs" —— 文件明明就在包里。
    //
    // 不直接信任 basename（XP3Archive::find 的宽松回退正是为此被绕开）：
    // 只有全包里**恰好一份**同名文件时才认，两份以上就是真歧义，照旧报找不到。
    if (gUniqueBasenameFallback &&
        n.find('/') == std::string::npos && gArchive && gArchive->isOpen()) {
        std::string only;
        int hits = 0;
        for (const auto& e : gArchive->entries()) {
            const std::string& nm = e.name;
            const size_t slash = nm.find_last_of('/');
            const std::string base = slash == std::string::npos ? nm : nm.substr(slash + 1);
            if (AsciiLower(base) != AsciiLower(n)) continue;
            ++hits;
            only = nm;
            if (hits > 1) break;
        }
        if (hits == 1) {
            if (countHit) {
                ++gAutoPathHits;
                gLastResolvedPath = only + " (unique basename)";
            }
            return only;
        }
    }
    return std::string();
}

bool ReadAll(const std::string& logical, std::vector<uint8_t>& out) {
    ++gReadCount;
    std::string n = Normalize(logical);
    out.clear();
    if (n.empty()) return false;
    // Storages 一旦介入就严格按官方 autoPath 规则解析：解析不到就是找不到，
    // 不再退回 XP3Archive::read() 的 basename 宽松回退。
    // autoPaths 为空时保留 M0/M1a/M1c/M2a 的旧行为，避免破坏既有自测。
    if (!gAutoPaths.empty()) {
        std::string resolved = ResolveStorage(logical, true);
        if (resolved.empty()) return false;
        n = resolved;
    }
    // M75：骨架自有文件只在 bundle 里取；游戏自己加的系统脚本照常从包里读。
    const bool sysPath = gIgnoreGameSystem && IsSystemPath(n);
    if (sysPath && BundleHas(n) && !gGameSystemFirst) {
        std::ifstream bf(gBundleRoot + "/" + n, std::ios::binary);
        if (bf) {
            bf.seekg(0, std::ios::end);
            std::streamoff bsz = bf.tellg();
            bf.seekg(0, std::ios::beg);
            if (bsz >= 0) {
                out.assign(static_cast<size_t>(bsz), 0);
                if (bsz > 0 && !out.empty())
                    bf.read(reinterpret_cast<char*>(out.data()), bsz);
                return true;
            }
        }
    }
    if (gArchive && gArchive->isOpen()) {
        std::string err;
        if (gArchive->read(n, out, &err)) return true;
    }
    const bool sysOnly = false;   // M75：见 ExistsRaw 的说明
    // M53：先读本游戏私有目录（新存档），读不到再回落公共根目录（老存档）。
    if (!gGameKey.empty() && !sysOnly && !gStorageRoot.empty()) {
        std::ifstream f(gStorageRoot + "/" + ScopedName(n), std::ios::binary);
        if (f) {
            f.seekg(0, std::ios::end);
            std::streamoff sz = f.tellg();
            f.seekg(0, std::ios::beg);
            if (sz >= 0) {
                out.assign(static_cast<size_t>(sz), 0);
                if (sz > 0 && !out.empty())
                    f.read(reinterpret_cast<char*>(out.data()), sz);
                return true;
            }
        }
    }
    const std::string* roots[2] = { &gStorageRoot, &gBundleRoot };
    for (const std::string* root : roots) {
        if (root->empty()) continue;
        if (sysOnly && root != &gBundleRoot) continue;
        std::ifstream f(*root + "/" + n, std::ios::binary);
        if (!f) continue;
        f.seekg(0, std::ios::end);
        std::streamoff sz = f.tellg();
        f.seekg(0, std::ios::beg);
        if (sz < 0) continue;
        out.assign(static_cast<size_t>(sz), 0);
        if (sz > 0 && !out.empty()) f.read(reinterpret_cast<char*>(out.data()), sz);
        return true;
    }
    return false;
}

void EnsureParentDirs(const std::string& path) {
    size_t pos = 0;
    while ((pos = path.find('/', pos)) != std::string::npos) {
        std::string d = path.substr(0, pos);
        if (!d.empty()) mkdir(d.c_str(), 0755);
        ++pos;
    }
}

bool WriteAll(const std::string& logical, const std::vector<uint8_t>& data) {
    ++gWriteCount;
    std::string n = Normalize(logical);
    if (n.empty() || gStorageRoot.empty()) return false;
    std::string p = gStorageRoot + "/" + ScopedName(n);
    EnsureParentDirs(p);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    if (!data.empty()) f.write(reinterpret_cast<const char*>(data.data()), data.size());
    return static_cast<bool>(f);
}

// ---------------------------------------------------------------------------
// 官方接口实现
// ---------------------------------------------------------------------------
class GBTextReadStream : public TJS::iTJSTextReadStream {
public:
    explicit GBTextReadStream(const std::string& name) {
        std::vector<uint8_t> raw;
        if (ReadAll(name, raw)) text_ = DecodeText(raw);
    }
    tjs_uint TJS_INTF_METHOD Read(TJS::tTJSString& targ, tjs_uint size) {
        size_t avail = text_.size() > pos_ ? text_.size() - pos_ : 0;
        size_t n = (size == 0 || size > avail) ? avail : static_cast<size_t>(size);
        std::wstring chunk = text_.substr(pos_, n);
        targ = TJS::tTJSString(chunk.c_str());
        pos_ += n;
        return static_cast<tjs_uint>(n);
    }
    void TJS_INTF_METHOD Destruct() { delete this; }
private:
    std::wstring text_;
    size_t pos_ = 0;
};

class GBTextWriteStream : public TJS::iTJSTextWriteStream {
public:
    explicit GBTextWriteStream(const std::string& name, bool discard = false)
        : name_(name), discard_(discard) {}
    void TJS_INTF_METHOD Write(const TJS::tTJSString& targ) {
        const tjs_char* p = targ.c_str();
        if (p) while (*p) buf_.push_back(static_cast<wchar_t>(*p++));
    }
    void TJS_INTF_METHOD Destruct() {
        // M50：只读运行时里的 system/ 写入走黑洞 —— 不落地，但也不报错。
        // 直接返回 null 会让 KAG 的 UpdateConfig 解引用空流炸掉（踩过）。
        if (!discard_) {
            std::string u8 = WideToUtf8(buf_.c_str());
            std::vector<uint8_t> data(u8.begin(), u8.end());
            WriteAll(name_, data);
        }
        delete this;
    }
private:
    std::string name_;
    bool discard_;
    std::wstring buf_;
};

class GBBinaryReadStream : public TJS::tTJSBinaryStream {
public:
    explicit GBBinaryReadStream(const std::string& name) { ok_ = ReadAll(name, data_); }
    // M129g：官方 TJSCreateBinaryStreamForRead 对**读不到**的名字返回 NULL；
    // 骨架一直无条件 new 一个 0 字节流，于是「文件不存在」和「空文件」在调用方
    // 眼里一模一样 —— KAG 的 autoPath 永远轮不到，宿主 decodeImage 也只能记一条
    // 没有原因的 read 失败。这里把 ReadAll 的结果带出去，让工厂能返回 NULL。
    bool ok() const { return ok_; }

    tjs_uint64 TJS_INTF_METHOD Seek(tjs_int64 offset, tjs_int whence) {
        tjs_int64 base = (whence == TJS_BS_SEEK_SET) ? 0
                       : (whence == TJS_BS_SEEK_CUR) ? static_cast<tjs_int64>(pos_)
                       : static_cast<tjs_int64>(data_.size());
        tjs_int64 np = base + offset;
        if (np < 0) np = 0;
        if (static_cast<tjs_uint64>(np) > data_.size()) np = static_cast<tjs_int64>(data_.size());
        pos_ = static_cast<tjs_uint64>(np);
        return pos_;
    }
    tjs_uint TJS_INTF_METHOD Read(void* buffer, tjs_uint read_size) {
        if (pos_ >= data_.size()) return 0;
        size_t n = data_.size() - static_cast<size_t>(pos_);
        if (n > read_size) n = read_size;
        std::memcpy(buffer, data_.data() + pos_, n);
        pos_ += n;
        return static_cast<tjs_uint>(n);
    }
    tjs_uint TJS_INTF_METHOD Write(const void*, tjs_uint) { return 0; }
    tjs_uint64 TJS_INTF_METHOD GetSize() { return data_.size(); }
private:
    std::vector<uint8_t> data_;
    tjs_uint64 pos_ = 0;
    bool ok_ = true;
};

class GBBinaryWriteStream : public TJS::tTJSBinaryStream {
public:
    explicit GBBinaryWriteStream(const std::string& name) : name_(name) {}
    ~GBBinaryWriteStream() {
        std::vector<uint8_t> snapshot(data_.begin(), data_.end());
        WriteAll(name_, snapshot);
    }
    tjs_uint64 TJS_INTF_METHOD Seek(tjs_int64 offset, tjs_int whence) {
        tjs_int64 base = (whence == TJS_BS_SEEK_SET) ? 0
                       : (whence == TJS_BS_SEEK_CUR) ? static_cast<tjs_int64>(pos_)
                       : static_cast<tjs_int64>(data_.size());
        tjs_int64 np = base + offset;
        if (np < 0) np = 0;
        if (static_cast<tjs_uint64>(np) > data_.size()) np = static_cast<tjs_int64>(data_.size());
        pos_ = static_cast<tjs_uint64>(np);
        return pos_;
    }
    tjs_uint TJS_INTF_METHOD Read(void* buffer, tjs_uint read_size) {
        if (pos_ >= data_.size()) return 0;
        size_t n = data_.size() - static_cast<size_t>(pos_);
        if (n > read_size) n = read_size;
        std::memcpy(buffer, data_.data() + pos_, n);
        pos_ += n;
        return static_cast<tjs_uint>(n);
    }
    tjs_uint TJS_INTF_METHOD Write(const void* buffer, tjs_uint write_size) {
        if (write_size == 0) return 0;
        size_t end = static_cast<size_t>(pos_) + write_size;
        if (end > data_.size()) data_.resize(end, 0);
        std::memcpy(data_.data() + pos_, buffer, write_size);
        pos_ += write_size;
        return write_size;
    }
    void TJS_INTF_METHOD SetEndOfStorage() {
        data_.resize(static_cast<size_t>(pos_));
    }
    tjs_uint64 TJS_INTF_METHOD GetSize() { return data_.size(); }
private:
    std::string name_;
    std::vector<uint8_t> data_;
    tjs_uint64 pos_ = 0;
};

TJS::iTJSTextReadStream* CreateTextRead(const ttstr& name, const ttstr&) {
    return new GBTextReadStream(WideToUtf8(name.c_str()));
}
TJS::iTJSTextWriteStream* CreateTextWrite(const ttstr& name, const ttstr&) {
    const std::string n = Normalize(WideToUtf8(name.c_str()));
    // M50：兼容模式下 `system/` 是只读的运行时。官方 UpdateConfig.tjs 会把
    // 配置写回 system/Config.tjs —— 让它写进内置 bundle，第二次启动就读到
    // 一份混了 Shift-JIS 的残档，tTJS 直接构造失败（实测过）。
    // 返回 NULL 时 KAG 的 UpdateConfig 自己会 catch，不影响剧情。
    if (gIgnoreGameSystem && IsSystemPath(n))
        return new GBTextWriteStream(n, true);
    return new GBTextWriteStream(WideToUtf8(name.c_str()));
}
TJS::tTJSBinaryStream* CreateBinaryRead(const ttstr& name, const ttstr&) {
    // M129g：读不到就返回 NULL（官方语义）。之前无条件给一个 0 字节流，
    // 让「不存在」伪装成「空文件」，把 autoPath 和缺图诊断都堵死了。
    GBBinaryReadStream* s = new GBBinaryReadStream(WideToUtf8(name.c_str()));
    if (!s->ok()) { delete s; return nullptr; }
    return s;
}
TJS::tTJSBinaryStream* CreateBinaryWrite(const ttstr& name, const ttstr&) {
    const std::string n = Normalize(WideToUtf8(name.c_str()));
    if (gIgnoreGameSystem && IsSystemPath(n)) return nullptr;
    return new GBBinaryWriteStream(WideToUtf8(name.c_str()));
}

}  // namespace

namespace galbox {
namespace host {
// M82：system/ 脚本改成「游戏包优先，骨架兜底」。
void SetGameSystemFirst(bool on) { gGameSystemFirst = on; }

// M4y：把 UTF-8 文本写成一份 storage（内部走 WriteAll，和官方 Storages 同一条路径）。
XP3Archive* InstalledArchive() { return gArchive; }

// M295：删掉一个 storage（存在则删，不存在也算成功）。路径解析与 WriteAll 同源
// （gStorageRoot + ScopedName），否则删的是别处的同名文件。用于清「章节已读」标记。
bool RemoveStorage(const std::string& name) {
    std::string n = Normalize(name);
    if (n.empty() || gStorageRoot.empty()) return false;
    std::string p = gStorageRoot + "/" + ScopedName(n);
    std::remove(p.c_str());
    return true;
}

bool WriteTextStorage(const std::string& name, const std::string& utf8) {
    std::vector<uint8_t> bytes(utf8.begin(), utf8.end());
    return WriteAll(name, bytes);
}

void Install(XP3Archive* archive,
             const std::string& storageRoot,
             const std::string& bundleRoot) {
    if (!gOrigTextRead)   gOrigTextRead   = TJS::TJSCreateTextStreamForRead;
    if (!gOrigTextWrite)  gOrigTextWrite  = TJS::TJSCreateTextStreamForWrite;
    if (!gOrigBinaryRead) gOrigBinaryRead = TJS::TJSCreateBinaryStreamForRead;
    if (!gOrigBinaryWrite) gOrigBinaryWrite = TJS::TJSCreateBinaryStreamForWrite;

    gArchive = archive;
    gStorageRoot = storageRoot;
    gBundleRoot = bundleRoot;
    gInstalled = true;
    // 每个游戏包都是一次全新的启动：官方 Initialize.tjs 会重新 addAutoPath，
    // 编码诊断也必须归零，否则后一次启动会「借」上一次的 shiftJisReads
    // 计数，让「本轮真的解码了几个官方脚本」这类判据说谎。
    ClearAutoPaths();
    gShiftJisReads = 0;
    gLastTextEncoding = "none";

    TJS::TJSCreateTextStreamForRead   = &CreateTextRead;
    TJS::TJSCreateTextStreamForWrite  = &CreateTextWrite;
    TJS::TJSCreateBinaryStreamForRead = &CreateBinaryRead;
    TJS::TJSCreateBinaryStreamForWrite = &CreateBinaryWrite;
}

void SetIgnoreGameSystem(bool v) { gIgnoreGameSystem = v; }
bool IgnoreGameSystem() { return gIgnoreGameSystem; }

void Uninstall() {
    gIgnoreGameSystem = false;
    gGameKey.clear();
    if (gOrigTextRead)   TJS::TJSCreateTextStreamForRead   = gOrigTextRead;
    if (gOrigTextWrite)  TJS::TJSCreateTextStreamForWrite  = gOrigTextWrite;
    if (gOrigBinaryRead) TJS::TJSCreateBinaryStreamForRead = gOrigBinaryRead;
    if (gOrigBinaryWrite) TJS::TJSCreateBinaryStreamForWrite = gOrigBinaryWrite;
    gArchive = nullptr;
    gStorageRoot.clear();
    gBundleRoot.clear();
    gInstalled = false;
    ClearAutoPaths();
}

bool IsInstalled() { return gInstalled; }
unsigned int ReadCallCount()  { return gReadCount; }
unsigned int WriteCallCount() { return gWriteCount; }

void ClearAutoPaths() {
    gAutoPaths.clear();
    gAutoPathHits = 0;
    gLastResolvedPath.clear();
}

void AddAutoPath(const std::string& path) {
    std::string p = NormalizeAutoPath(path);
    if (p.empty()) return;
    // 官方允许重复 add，后面的优先；这里不去重，保持插入顺序即优先级。
    gAutoPaths.push_back(p);
}

// M85：官方 Storages.removeAutoPath。真包 custom.tjs 会把自己加的路径摘掉，
// 不实现就整条初始化链断在这里。语义按官方：删除最后一个匹配项。
void RemoveAutoPath(const std::string& path) {
    std::string p = NormalizeAutoPath(path);
    if (p.empty()) return;
    for (size_t i = gAutoPaths.size(); i > 0; --i) {
        if (gAutoPaths[i - 1] == p) { gAutoPaths.erase(gAutoPaths.begin() + (i - 1)); break; }
    }
}

unsigned int AutoPathCount() { return static_cast<unsigned int>(gAutoPaths.size()); }

unsigned int AutoPathHitCount() { return gAutoPathHits; }

std::string LastResolvedPath() { return gLastResolvedPath; }

void SetUniqueBasenameFallback(bool on) { gUniqueBasenameFallback = on; }

bool IsExistentStorage(const std::string& name) {
    return !ResolveStorage(name, false).empty();
}

std::string GetPlacedPath(const std::string& name) {
    return ResolveStorage(name, false);
}

// M26：把匿名命名空间里的解码器导出成本 TU 外可见（宿主侧预解析剧本用）。
std::wstring DecodeText(const std::vector<uint8_t>& d) {
  return ::DecodeText(d);
}

const char* LastTextEncoding() { return gLastTextEncoding; }

unsigned int ShiftJisReadCount() { return gShiftJisReads; }

std::string StorageRootPath() { return gStorageRoot; }

// M53：设置 per-game 隔离目录。key 只允许 [A-Za-z0-9_-]，其余字符丢掉；
// 空串 = 关闭隔离（回到旧行为）。清洗比报错好：包名里什么字符都有。
void SetGameKey(const std::string& key) {
    std::string k;
    for (char c : key) {
        if (k.size() >= 64) break;
        if (IsSafeKeyChar(c)) k.push_back(c);
    }
    gGameKey = k;
}

std::string GameKey() { return gGameKey; }

}  // namespace host
}  // namespace galbox
