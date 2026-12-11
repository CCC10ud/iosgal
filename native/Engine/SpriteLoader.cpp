// GalBox Native Engine - character sprite loader.
//
// Ties the three table files inside an XP3 archive together and produces the
// list of layers that make up one character pose:
//
//   fgimage\<name>.stand          base artwork names and level offsets
//   fgimage\<dir>\<base>_<n>.txt  layer table (positions, ids, groups)
//   fgimage\<base>_info.txt       index: which layers a (dress, face) picks
//
// The layout differs between games, so the pieces are located by scanning
// the archive index rather than by hard-coded paths.
#include "SpriteLoader.hpp"

#include "CharacterSprite.hpp"
#include "XP3Archive.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace galbox {
namespace {

std::string toLowerAscii(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string baseName(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return (slash == std::string::npos) ? path : path.substr(slash + 1);
}

std::string dirName(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return (slash == std::string::npos) ? std::string() : path.substr(0, slash);
}

// Pull the first "filename:'...'" out of a .stand file.
std::string firstStandFilename(const std::string& text) {
    size_t p = text.find("filename:");
    if (p == std::string::npos) return std::string();
    size_t q1 = text.find('\'', p);
    if (q1 == std::string::npos) return std::string();
    size_t q2 = text.find('\'', q1 + 1);
    if (q2 == std::string::npos) return std::string();
    return text.substr(q1 + 1, q2 - q1 - 1);
}

}  // namespace

bool loadSpriteSheet(XP3Archive& archive, const std::string& standName,
                     SpriteSheet& sheet, std::string* err) {
    sheet = SpriteSheet();

    // 1) The .stand file gives the base artwork names; the first one is the
    //    stem used by the layer table and the index file.
    std::vector<uint8_t> raw;
    std::string rerr;
    if (!archive.read(standName, raw, &rerr)) {
        if (err) *err = "读取立绘定义失败: " + rerr;
        return false;
    }
    std::string standText;
    if (!decodeSpriteText(raw, standText, &rerr)) {
        if (err) *err = "立绘定义编码无法识别: " + rerr;
        return false;
    }
    if (!parseSpriteStand(standText, sheet, &rerr)) {
        if (err) *err = rerr;
        return false;
    }
    std::string stem = firstStandFilename(standText);
    if (stem.empty()) {
        if (err) *err = "立绘定义里没有 filename";
        return false;
    }

    // 2) Find the layer table: a file named "<stem>_<n>.txt" inside an
    //    fgimage sub-directory. The trailing number selects the variant.
    std::string tablePath, tableDir;
    const std::string stemLower = toLowerAscii(stem);
    const std::string txtSuffix = ".txt";
    for (const XP3Entry& e : archive.entries()) {
        std::string bn = toLowerAscii(baseName(e.name));
        // Accept "<stem>_<digits>.txt" only; the .tlg layer images share the
        // same prefix and must not be mistaken for the table.
        if (bn.size() <= stemLower.size() + txtSuffix.size() + 1) continue;
        // The prefix must match the stem exactly: other characters have
        // same-length names ("茉子a" vs "芳乃a") and would slip through.
        if (bn.compare(0, stemLower.size(), stemLower) != 0) continue;
        if (bn.compare(bn.size() - txtSuffix.size(), txtSuffix.size(), txtSuffix) != 0)
            continue;
        std::string mid = bn.substr(stemLower.size(),
                                    bn.size() - stemLower.size() - txtSuffix.size());
        if (mid.empty() || mid[0] != '_') continue;
        bool allDigits = true;
        for (size_t i = 1; i < mid.size(); ++i)
            if (!std::isdigit((unsigned char)mid[i])) allDigits = false;
        if (!allDigits) continue;
        tablePath = e.name;
        tableDir = dirName(e.name);
        break;
    }
    if (tablePath.empty()) {
        if (err) *err = "找不到立绘图层表: " + stem;
        return false;
    }
    sheet.dirPath = tableDir;
    sheet.fileStem = baseName(tablePath);
    size_t dot = sheet.fileStem.find_last_of('.');
    if (dot != std::string::npos) sheet.fileStem = sheet.fileStem.substr(0, dot);

    // 3) Read the layer table.
    raw.clear();
    if (!archive.read(tablePath, raw, &rerr)) {
        if (err) *err = "读取图层表失败: " + rerr;
        return false;
    }
    std::string tableText;
    if (!decodeSpriteText(raw, tableText, &rerr)) {
        if (err) *err = "图层表编码无法识别: " + rerr;
        return false;
    }
    if (!parseSpriteLayerTable(tableText, sheet, &rerr)) {
        if (err) *err = rerr;
        return false;
    }

    // 4) Read the index file: "fgimage\<stem>_info.txt".
    std::string infoPath;
    for (const XP3Entry& e : archive.entries()) {
        std::string bn = toLowerAscii(baseName(e.name));
        if (bn == toLowerAscii(stem) + "_info.txt") { infoPath = e.name; break; }
    }
    if (infoPath.empty()) {
        if (err) *err = "找不到立绘索引表: " + stem;
        return false;
    }
    raw.clear();
    if (!archive.read(infoPath, raw, &rerr)) {
        if (err) *err = "读取索引表失败: " + rerr;
        return false;
    }
    std::string infoText;
    if (!decodeSpriteText(raw, infoText, &rerr)) {
        if (err) *err = "索引表编码无法识别: " + rerr;
        return false;
    }
    if (!parseSpriteIndex(infoText, sheet, &rerr)) {
        if (err) *err = rerr;
        return false;
    }
    sheet.ok = true;
    return true;
}

bool standSpriteBase(XP3Archive& archive, const std::string& standName,
                     std::string* out, std::string* err) {
    SpriteSheet sheet;
    if (!loadSpriteSheet(archive, standName, sheet, err)) return false;
    // sheet.fileStem 是 <base>_<variant>（"芳乃a_0"），而 KAG 的 [fg] 要的基名
    // 是 <base>（"芳乃a"）—— 它自己再拼 "_0.txt" / "_0_<id>.tlg"。
    std::string base = sheet.fileStem;
    size_t us = base.rfind('_');
    if (us != std::string::npos) {
        bool digits = us + 1 < base.size();
        for (size_t i = us + 1; i < base.size(); ++i)
            if (!std::isdigit((unsigned char)base[i])) digits = false;
        if (digits) base = base.substr(0, us);
    }
    if (!out) return true;
    if (base.empty() || sheet.dirPath.empty()) {
        if (err) *err = "立绘定义定位不到层表";
        return false;
    }
    std::string p = sheet.dirPath + "/" + base;
    for (size_t i = 0; i < p.size(); ++i)
        if (p[i] == '\\') p[i] = '/';
    *out = p;
    return true;
}

bool spriteLayersFor(XP3Archive& archive, const std::string& standName,
                     const std::string& dress, const std::string& face,
                     std::vector<SpritePiece>& out, std::string* err) {
    SpriteSheet sheet;
    if (!loadSpriteSheet(archive, standName, sheet, err)) return false;
    const bool ok = sheet.select(dress, face, out, err);
    if (std::getenv("GALBOX_SPRITE_DBG")) {
        std::fprintf(stderr, "[spr] %s dress=<%s> face=<%s> ok=%d n=%zu err=%s ids=",
                     standName.c_str(), dress.c_str(), face.c_str(), ok ? 1 : 0,
                     out.size(), err ? err->c_str() : "");
        for (const auto &p : out) std::fprintf(stderr, "%d ", p.layerId);
        std::fprintf(stderr, "\n");
    }
    return ok;
}

}  // namespace galbox
