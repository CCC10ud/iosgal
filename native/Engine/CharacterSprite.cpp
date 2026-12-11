#include "CharacterSprite.hpp"

#include <algorithm>
#include <cstdlib>

namespace galbox {
namespace {

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : text) {
        if (c == '\r') continue;
        if (c == '\n') { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::vector<std::string> splitTab(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == '\t') { out.push_back(cur); cur.clear(); continue; }
        cur += c;
    }
    out.push_back(cur);
    return out;
}

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return std::string();
    size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

int toInt(const std::string& s, int def = 0) {
    std::string t = trim(s);
    if (t.empty()) return def;
    return (int)std::strtol(t.c_str(), nullptr, 10);
}

// Split "group/layer" into its two halves. Layer names may contain '/'?
// In practice the group is the first path element only.
void splitGroupLayer(const std::string& value, std::string& group, std::string& layer) {
    size_t slash = value.find('/');
    if (slash == std::string::npos) { group.clear(); layer = value; return; }
    group = value.substr(0, slash);
    layer = value.substr(slash + 1);
}

}  // namespace

bool parseSpriteLayerTable(const std::string& text, SpriteSheet& sheet, std::string* err) {
    std::vector<std::string> lines = splitLines(text);
    if (lines.size() < 2) {
        if (err) *err = "图层表为空";
        return false;
    }
    // Row 2 holds the canvas size in the width/height columns.
    {
        std::vector<std::string> f = splitTab(lines[1]);
        if (f.size() >= 5) {
            sheet.canvasWidth = toInt(f[4]);
            sheet.canvasHeight = toInt(f[5]);
        }
    }
    for (size_t i = 2; i < lines.size(); ++i) {
        if (trim(lines[i]).empty()) continue;
        std::vector<std::string> f = splitTab(lines[i]);
        if (f.size() < 10) continue;
        SpriteLayer L;
        L.name = trim(f[1]);
        L.left = toInt(f[2]);
        L.top = toInt(f[3]);
        L.width = toInt(f[4]);
        L.height = toInt(f[5]);
        L.visible = toInt(f[8]) != 0;
        L.layerId = toInt(f[9]);
        L.group = (f.size() > 10) ? trim(f[10]) : std::string();
        if (L.layerId == 0 || L.name.empty()) continue;
        // First occurrence wins: the table lists a layer once per variant file.
        if (sheet.layers.find(L.layerId) == sheet.layers.end())
            sheet.layers[L.layerId] = L;
    }
    if (sheet.layers.empty()) {
        if (err) *err = "图层表里没有可用图层";
        return false;
    }
    return true;
}

bool parseSpriteIndex(const std::string& text, SpriteSheet& sheet, std::string* err) {
    std::vector<std::string> lines = splitLines(text);
    size_t added = 0;
    for (const std::string& line : lines) {
        if (trim(line).empty()) continue;
        std::vector<std::string> f = splitTab(line);
        if (f.size() < 4) continue;
        SpriteIndexRow r;
        r.kind = trim(f[0]);
        r.key = trim(f[1]);
        r.sub = trim(f[2]);
        if (r.kind != "face" && r.kind != "dress") continue;
        // The two row shapes differ:
        //   face  <key> base <group/layer>      -> 4 columns
        //   dress <name> diff <1|2> <layer>      -> 5 columns
        if (r.sub == "base") {
            r.value.clear();
            r.layerName = trim(f[3]);
        } else {
            r.value = trim(f[3]);
            r.layerName = (f.size() > 4) ? trim(f[4]) : std::string();
        }
        if (r.layerName.empty()) continue;
        sheet.index.push_back(r);
        ++added;
    }
    if (added == 0) {
        if (err) *err = "索引表里没有 face/dress 条目";
        return false;
    }
    return true;
}

bool parseSpriteStand(const std::string& text, SpriteSheet& sheet, std::string* err) {
    // The file is a TJS array of records:
    //   %[ filename:'芳乃a', xoffset:32, yoffset:180, leveloffset:[[0,-16],...], ],
    // Records are separated by "%[" ... "]," so a simple scan is enough.
    size_t pos = 0;
    size_t records = 0;
    while (true) {
        size_t open = text.find("%[", pos);
        if (open == std::string::npos) break;
        size_t close = text.find(']', open);
        if (close == std::string::npos) break;
        std::string body = text.substr(open + 2, close - open - 2);

        std::string filename;
        size_t fp = body.find("filename:");
        if (fp != std::string::npos) {
            size_t q1 = body.find('\'', fp);
            size_t q2 = (q1 == std::string::npos) ? q1 : body.find('\'', q1 + 1);
            if (q1 != std::string::npos && q2 != std::string::npos)
                filename = body.substr(q1 + 1, q2 - q1 - 1);
        }
        size_t xp = body.find("xoffset:");
        if (xp != std::string::npos) sheet.xOffset = toInt(body.substr(xp + 8));
        size_t yp = body.find("yoffset:");
        if (yp != std::string::npos) sheet.yOffset = toInt(body.substr(yp + 8));

        // leveloffset:[[0,-16],[0,-8],...]
        size_t lp = body.find("leveloffset:");
        if (lp != std::string::npos) {
            size_t lb = body.find('[', lp + 11);
            if (lb != std::string::npos) {
                int depth = 0;
                size_t q = lb;
                for (; q < body.size(); ++q) {
                    if (body[q] == '[') ++depth;
                    else if (body[q] == ']') { if (--depth == 0) break; }
                }
                std::string arr = body.substr(lb, q - lb + 1);
                std::string cur;
                for (char c : arr) {
                    if (c == '[' || c == ']') {
                        std::string t = trim(cur);
                        if (!t.empty()) sheet.levelOffsets.push_back(t);
                        cur.clear();
                        continue;
                    }
                    cur += c;
                }
            }
        }

        // The .stand file lists the base artwork variants in order; the dress
        // names come from the index table, so keep the file names indexed by
        // their order of appearance.
        if (!filename.empty()) {
            // Store as "variant<N>" -> filename; the index table's dress
            // entries reference the layer names, not the stand entries, so we
            // keep both lists in order.
            sheet.dressBase["#" + std::to_string(records)] = filename;
        }
        ++records;
        pos = close + 1;
    }
    if (records == 0) {
        if (err) *err = ".stand 里没有记录";
        return false;
    }
    return true;
}

std::string spriteLayerFileName(const std::string& fileStem, int layerId) {
    return fileStem + "_" + std::to_string(layerId) + ".tlg";
}

bool decodeSpriteText(const std::vector<uint8_t>& bytes, std::string& out, std::string* err) {
    out.clear();
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) {
        // UTF-16LE with BOM.
        out.reserve(bytes.size() / 2);
        for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
            uint32_t cp = (uint32_t)bytes[i] | ((uint32_t)bytes[i + 1] << 8);
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < bytes.size()) {
                uint32_t lo = (uint32_t)bytes[i + 2] | ((uint32_t)bytes[i + 3] << 8);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    i += 2;
                }
            }
            // UTF-8 encode the code point.
            if (cp < 0x80) {
                out += (char)cp;
            } else if (cp < 0x800) {
                out += (char)(0xC0 | (cp >> 6));
                out += (char)(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                out += (char)(0xE0 | (cp >> 12));
                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                out += (char)(0x80 | (cp & 0x3F));
            } else {
                out += (char)(0xF0 | (cp >> 18));
                out += (char)(0x80 | ((cp >> 12) & 0x3F));
                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                out += (char)(0x80 | (cp & 0x3F));
            }
        }
        return true;
    }
    if (bytes.size() >= 2 && bytes[0] == 0xFE && bytes[1] == 0xFF) {
        // UTF-16BE with BOM.
        out.reserve(bytes.size() / 2);
        for (size_t i = 2; i + 1 < bytes.size(); i += 2) {
            uint32_t cp = ((uint32_t)bytes[i] << 8) | (uint32_t)bytes[i + 1];
            if (cp < 0x80) out += (char)cp;
            else if (cp < 0x800) {
                out += (char)(0xC0 | (cp >> 6));
                out += (char)(0x80 | (cp & 0x3F));
            } else {
                out += (char)(0xE0 | (cp >> 12));
                out += (char)(0x80 | ((cp >> 6) & 0x3F));
                out += (char)(0x80 | (cp & 0x3F));
            }
        }
        return true;
    }
    if (bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        out.assign(bytes.begin() + 3, bytes.end());
        return true;
    }
    // Plain UTF-8: valid as long as it is not obviously UTF-16 without BOM.
    bool looksUtf16 = bytes.size() >= 4 && bytes[1] == 0x00 && bytes[3] == 0x00;
    if (!looksUtf16) {
        out.assign(bytes.begin(), bytes.end());
        return true;
    }
    if (err) *err = "表文件编码无法识别（无 BOM 的 UTF-16？）";
    return false;
}

namespace {

// Find the layer row whose (group, name) matches. Layers listed without a
// group are matched by name alone.
const SpriteLayer* findLayer(const SpriteSheet& sheet, const std::string& group,
                             const std::string& name) {
    for (const auto& kv : sheet.layers) {
        const SpriteLayer& L = kv.second;
        if (L.name != name) continue;
        if (group.empty() || L.group == group) return &L;
    }
    return nullptr;
}

// The index file names a group by its display name ("表情", "表情（追加）",
// "涙あり") while the layer table stores the group as a numeric id. Each
// group has a standalone layer whose layer_id equals the group id and whose
// name is the group's display name, so build that mapping once.
std::map<std::string, std::string> buildGroupNames(const SpriteSheet& sheet) {
    std::map<std::string, std::string> byId;
    for (const auto& kv : sheet.layers) {
        const SpriteLayer& L = kv.second;
        if (!L.group.empty()) continue;
        // A standalone layer that is also the id of some group names it.
        bool isGroupName = false;
        for (const auto& kv2 : sheet.layers) {
            if (kv2.second.group == std::to_string(L.layerId)) { isGroupName = true; break; }
        }
        if (isGroupName) byId[std::to_string(L.layerId)] = L.name;
    }
    // Map display name -> group id.
    std::map<std::string, std::string> byName;
    for (const auto& kv : byId) byName[kv.second] = kv.first;
    return byName;
}

}  // namespace

bool SpriteSheet::select(const std::string& dress, const std::string& face,
                         std::vector<SpritePiece>& out, std::string* err) const {
    out.clear();

    // ---- dress layers -----------------------------------------------------
    // "dress <name> diff <1|2> <layer>" — the index lists two variants of a
    // dress: diff 1 is the plain outfit, diff 2 the variant with the arm
    // difference. They are alternatives, so only one diff group is used; the
    // hair layer is repeated in both and must not be drawn twice.
    std::vector<std::string> dressLayers;
    std::string dressDiff;
    for (const SpriteIndexRow& r : index) {
        if (r.kind != "dress") continue;
        if (r.key != dress) continue;
        // M263：**两个 diff 都要**。`diff 1` 是身体本体、`diff 2` 是「腕差分」
        // （手臂/袖子单独一层）。只取 diff 1 时角色没有手臂：实测芦花的
        // 黄色和服右侧是一条直边，像被刀切开。两张叠起来才是完整立绘；
        // 重名层（髪かぶせ 在两组里各出现一次）靠下面的去重处理。
        if (dressDiff.empty()) dressDiff = r.value;
        if (std::find(dressLayers.begin(), dressLayers.end(), r.layerName) !=
            dressLayers.end())
            continue;                                // already added (e.g. hair)
        dressLayers.push_back(r.layerName);
    }
    if (dressLayers.empty()) {
        if (err) *err = "索引表里没有 dress=" + dress;
        return false;
    }

    // ---- face layers ------------------------------------------------------
    // "face 04 base 表情/きょとん" and possibly a second row for the same
    // key adding an extra layer ("頬" for the "h" variant, a tear layer for
    // the "n" variant).
    std::vector<std::string> faceValues;
    for (const SpriteIndexRow& r : index) {
        if (r.kind != "face") continue;
        if (r.key != face) continue;
        faceValues.push_back(r.layerName);
    }
    if (faceValues.empty()) {
        if (err) *err = "索引表里没有 face=" + face;
        return false;
    }

    // A face key may carry a variant suffix; the index already lists the
    // extra layer for it, so nothing else is needed here.

    // ---- resolve every selected layer --------------------------------------
    std::map<std::string, std::string> groupNameToId = buildGroupNames(*this);

    auto addLayer = [&](const std::string& groupName, const std::string& layerName) -> bool {
        // The index names the group by display name; the layer table stores a
        // numeric group id, so translate first.
        std::string groupId;
        if (!groupName.empty()) {
            auto it = groupNameToId.find(groupName);
            if (it == groupNameToId.end()) return false;
            groupId = it->second;
        }
        const SpriteLayer* L = findLayer(*this, groupId, layerName);
        if (!L) return false;
        SpritePiece p;
        p.layerId = L->layerId;
        p.fileStem = fileStem;
        p.groupName = L->group;
        p.layerName = L->name;
        p.left = L->left;
        p.top = L->top;
        p.width = L->width;
        p.height = L->height;
        p.archivePath = dirPath + "\\" + spriteLayerFileName(fileStem, L->layerId);
        out.push_back(p);
        return true;
    };

    for (const std::string& name : dressLayers) {
        // Dress rows carry a bare layer name; find it in any group.
        if (!addLayer(std::string(), name)) {
            if (err) *err = "图层表里找不到服装层: " + name;
            return false;
        }
    }
    for (const std::string& value : faceValues) {
        std::string group, layer;
        splitGroupLayer(value, group, layer);
        // M263：`表情/表情` 这种「组名/组名」指的是**这一组里当前可见的那一层**，
        // 不是组容器本身。组容器那一条的 left/top/宽高是 0 或整张立绘，
        // 直接当图挂上去会和真正的身体层叠成一团（实测芳乃同时出现两具身体，
        // 右侧被硬切掉一半）。
        if (group == layer || layer.empty()) {
            std::string groupId;
            auto it = groupNameToId.find(group);
            if (it != groupNameToId.end()) groupId = it->second;
            const SpriteLayer* pick = nullptr;
            for (const auto& kv : layers) {
                const SpriteLayer& L = kv.second;
                if (L.group != groupId) continue;
                if (L.name == group) continue;          // 组容器，跳过
                if (!pick) pick = &L;
                if (L.visible) { pick = &L; break; }    // 表里标 visible=1 的就是默认表情
            }
            if (!pick) {
                if (err) *err = "表情组里没有可用的层: " + value;
                return false;
            }
            SpritePiece p;
            p.layerId = pick->layerId;
            p.fileStem = fileStem;
            p.groupName = pick->group;
            p.layerName = pick->name;
            p.left = pick->left;
            p.top = pick->top;
            p.width = pick->width;
            p.height = pick->height;
            p.archivePath = dirPath + "\\" + spriteLayerFileName(fileStem, pick->layerId);
            out.push_back(p);
            continue;
        }
        if (!addLayer(group, layer)) {
            if (err) *err = "图层表里找不到表情层: " + value;
            return false;
        }
    }
    return true;
}

}  // namespace galbox
