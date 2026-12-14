// PSB/SCN reader + translator. See ScnEngine.hpp and tools/psb_scn.py.
#include "ScnEngine.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace galbox {

const PsbValue* PsbValue::get(const std::string& key) const {
    if (kind != Kind::Object) return nullptr;
    for (const auto& kv : obj) if (kv.first == key) return &kv.second;
    return nullptr;
}
const PsbValue* PsbValue::at(size_t idx) const {
    if (kind != Kind::Array || idx >= arr.size()) return nullptr;
    return &arr[idx];
}
size_t PsbValue::size() const {
    if (kind == Kind::Array) return arr.size();
    if (kind == Kind::Object) return obj.size();
    return 0;
}

namespace {

struct Reader {
    const std::vector<uint8_t>& d;
    std::string err;
    std::vector<uint64_t> strOffs;
    size_t strDataOff = 0;
    explicit Reader(const std::vector<uint8_t>& data) : d(data) {}

    std::string stringAt(uint64_t idx) const {
        if (idx >= strOffs.size()) return "";
        size_t p = strDataOff + (size_t)strOffs[(size_t)idx];
        size_t e = p;
        while (e < d.size() && d[e] != 0) ++e;
        return std::string((const char*)d.data() + p, e - p);
    }
    bool fail(const std::string& msg) { err = msg; return false; }
    uint8_t u8(size_t p) const {
        if (p >= d.size()) return 0;
        return d[p];
    }
    uint16_t u16(size_t p) const {
        return (uint16_t)((p + 1 < d.size() ? d[p + 1] : 0) << 8 | u8(p));
    }
    uint32_t u32(size_t p) const {
        uint32_t v = 0;
        for (int k = 0; k < 4; ++k) v |= (uint32_t)u8(p + k) << (8 * k);
        return v;
    }
    // PSB uses "compact" little-endian unsigned ints, 1..8 bytes.
    uint64_t compact(size_t p, size_t n, size_t* end) const {
        uint64_t v = 0;
        for (size_t k = 0; k < n && p + k < d.size(); ++k)
            v |= (uint64_t)d[p + k] << (8 * k);
        if (end) *end = p + n;
        return v;
    }
    // An ArrayN header: marker byte 0x0D..0x14 => count-width 1..8.
    // Followed by count bytes, then an entry-type marker whose width is
    // entryMarker - 0x0C (FreeMote encodes width as 0x0C+width, not 0x04+width).
    bool array(size_t pos, std::vector<uint64_t>& out, size_t* end) {
        uint8_t t = u8(pos);
        if (t < 0x0D || t > 0x14) return fail("bad array marker at " + std::to_string(pos));
        size_t n = t - 0x0C;
        size_t p = 0;
        uint64_t count = compact(pos + 1, n, &p);
        if (count > d.size()) return fail("array count too large at " + std::to_string(pos));
        uint8_t et = u8(p);
        if (et < 0x0C || et > 0x14) return fail("bad array entry marker at " + std::to_string(p));
        size_t width = et - 0x0C;
        ++p;
        out.clear();
        out.reserve((size_t)count);
        for (uint64_t i = 0; i < count; ++i) {
            size_t next = 0;
            out.push_back(compact(p, width, &next));
            p = next;
        }
        if (end) *end = p;
        return true;
    }
};

bool unpackObj(Reader& r, size_t pos, PsbValue& out,
               const std::vector<std::string>& names);

// Decode the name trie: charset array + names-data array + name-index array.
bool readNames(Reader& r, size_t off, std::vector<std::string>& names) {
    std::vector<uint64_t> charset, data, idxs;
    size_t p = 0;
    if (!r.array(off, charset, &p)) return false;
    if (!r.array(p, data, &p)) return false;
    if (!r.array(p, idxs, &p)) return false;
    names.clear();
    for (uint64_t idx : idxs) {
        std::vector<int> bytes;
        if (idx >= data.size()) return r.fail("name index out of range");
        uint64_t cur = data[(size_t)idx];  // psb_scn.py: chr = names_data[idx]
        size_t guard = 0;
        while (cur != 0 && guard++ < 4096) {
            if (cur >= data.size() || cur >= charset.size())
                return r.fail("name trie index out of range");
            uint64_t code = data[(size_t)cur];
            if (code >= charset.size()) return r.fail("name charset index out of range");
            bytes.push_back((int)((cur - charset[(size_t)code]) & 0xFF));
            cur = code;
        }
        std::string name;
        for (auto it = bytes.rbegin(); it != bytes.rend(); ++it)
            name.push_back((char)(*it & 0xFF));
        names.push_back(name);
    }
    return true;
}

bool unpackObj(Reader& r, size_t pos, PsbValue& out,
               const std::vector<std::string>& names) {
    uint8_t t = r.u8(pos);
    size_t p = pos + 1;
    if (t == 0x00 || t == 0x01) { out.kind = PsbValue::Kind::Null; return true; }
    if (t == 0x02) { out.kind = PsbValue::Kind::Bool; out.b = false; return true; }
    if (t == 0x03) { out.kind = PsbValue::Kind::Bool; out.b = true; return true; }
    if (t == 0x04) { out.kind = PsbValue::Kind::Int; out.i = 0; return true; }
    if (t >= 0x05 && t <= 0x0C) {
        size_t n = (t <= 0x08) ? (size_t)(t - 0x04) : (size_t)(t - 0x09);
        int64_t v = 0;
        for (size_t k = 0; k < n && p + k < r.d.size(); ++k)
            v |= (int64_t)r.d[p + k] << (8 * k);
        // M301：**所有** n<8 的有符号整数都要做符号扩展，不只是 t>0x08 那几种。
        // 原来只在 t=0x09..0x0C 上补，于是 t=0x05..0x08（1~4 字节）把
        // 0xFF10 读成 +65296：真包里 `xpos=-240` 的 DualCharacter 站位全变成
        // 「往右飞 65296 像素」，多人物一上屏就出画。`zpos=-60`、`ypos=-350`
        // 这些负值同理，一直是错的。
        if (n < 8 && (r.d[p + n - 1] & 0x80)) v -= (int64_t)1 << (8 * n);
        out.kind = PsbValue::Kind::Int; out.i = v; return true;
    }
    if (t >= 0x0D && t <= 0x14) {
        std::vector<uint64_t> vals;
        if (!r.array(p - 1, vals, nullptr)) return false;
        out.kind = PsbValue::Kind::Array; out.arr.clear();
        for (uint64_t v : vals) { PsbValue x; x.kind = PsbValue::Kind::Int; x.i = (int64_t)v; out.arr.push_back(x); }
        return true;
    }
    if (t >= 0x15 && t <= 0x18) {
        size_t n = t - 0x14;
        size_t q = 0;
        uint64_t idx = r.compact(p, n, &q);
        out.kind = PsbValue::Kind::Str; out.s = r.stringAt(idx);
        return true;
    }
    if (t >= 0x19 && t <= 0x1C) {
        size_t n = t - 0x18;
        size_t q = 0;
        uint64_t idx = r.compact(p, n, &q);
        out.kind = PsbValue::Kind::Resource; out.i = (int64_t)idx;
        return true;
    }
    if (t >= 0x1D && t <= 0x1F) {
        // float/double: not used by SCN schema we translate; store as double.
        size_t n = (t == 0x1F) ? 8 : 4;
        double v = 0;
        if (t == 0x1F) {
            uint64_t bits = r.compact(p, 8, nullptr);
            std::memcpy(&v, &bits, 8);
        } else {
            uint32_t bits = (uint32_t)r.compact(p, 4, nullptr);
            float f = 0; std::memcpy(&f, &bits, 4); v = f;
        }
        out.kind = PsbValue::Kind::Double; out.d = v; return true;
    }
    if (t == 0x20) {  // list: ONE offsets array, then payload at its end.
        // psb_scn.py: offsets, start = self._psb_array(p)  (start = end pos)
        // then unpack(start + off). Reading a second array here shifts every
        // following byte and breaks real + synthetic SCN parsing.
        std::vector<uint64_t> offs;
        size_t q = 0;
        if (!r.array(p, offs, &q)) return false;
        out.kind = PsbValue::Kind::Array; out.arr.clear();
        for (uint64_t off : offs) {
            PsbValue child;
            if (!unpackObj(r, q + (size_t)off, child, names)) return false;
            out.arr.push_back(child);
        }
        return true;
    }
    if (t == 0x21) {  // dictionary
        std::vector<uint64_t> nameIdx, offs;
        size_t q = 0;
        if (!r.array(p, nameIdx, &q)) return false;
        if (!r.array(q, offs, &q)) return false;
        out.kind = PsbValue::Kind::Object; out.obj.clear();
        for (size_t k = 0; k < nameIdx.size() && k < offs.size(); ++k) {
            std::string key = nameIdx[k] < names.size() ? names[(size_t)nameIdx[k]] : "";
            PsbValue child;
            if (!unpackObj(r, q + (size_t)offs[k], child, names)) return false;
            out.obj.emplace_back(key, child);
        }
        return true;
    }
    if (t >= 0x22 && t <= 0x25) {
        size_t n = t - 0x21;
        size_t q = 0;
        uint64_t idx = r.compact(p, n, &q);
        out.kind = PsbValue::Kind::Resource; out.i = (int64_t)idx;
        return true;
    }
    return r.fail("unknown object type 0x" + std::to_string(t) + " at " + std::to_string(pos));
}

bool parsePsbImpl(const std::vector<uint8_t>& data, PsbValue& out, std::string* err) {
    Reader r(data);
    auto bad = [&](const std::string& m) -> bool { if (err) *err = m; return false; };
    if (data.size() < 44 || data[0] != 'P' || data[1] != 'S' || data[2] != 'B')
        return bad("not a PSB file");
    uint16_t version = r.u16(4);
    uint32_t headerLength = r.u32(8);
    uint32_t offNames = r.u32(12);
    uint32_t offStrings = r.u32(16);
    uint32_t offStringsData = r.u32(20);
    uint32_t offEntries = r.u32(36);
    uint32_t expected = version < 3 ? 40 : (version > 3 ? 56 : 44);
    if (headerLength != expected || offNames != expected)
        return bad("encrypted/odd PSB header is not supported");
    uint8_t marker = r.u8(expected);
    if (marker < 0x0D || marker > 0x14)
        return bad("PSB body appears encrypted (no ArrayN marker)");

    std::vector<std::string> names;
    if (!readNames(r, offNames, names)) return bad(r.err);

    size_t q = 0;
    if (!r.array(offStrings, r.strOffs, &q)) return bad(r.err);
    r.strDataOff = offStringsData;

    if (!unpackObj(r, offEntries, out, names)) return bad(r.err);
    return true;
}

// ---- language helpers (mirror tools/scn2script.py) ----
std::string langText(const PsbValue* v, int index) {
    if (!v || !v->isArray() || index < 0 || (size_t)index >= v->size()) return "";
    const PsbValue* item = v->at((size_t)index);
    if (!item) return "";
    if (item->isString()) return item->s;
    if (item->isArray()) {
        std::string last;
        for (const auto& c : item->arr) if (c.isString() && !c.s.empty()) last = c.s;
        return last;
    }
    if (item->isObject()) {
        for (const char* key : {"text", "speechtext", "searchtext"}) {
            const PsbValue* s = item->get(key);
            if (s && s->isString() && !s->s.empty()) return s->s;
        }
    }
    return "";
}

// Cues carried by a dialogue's environment snapshot. The BGM entry also
// carries the loop flag and the volume the game set (0..100), which the
// translated [playbgm] tag must preserve or the music plays at the wrong level.
struct EnvCues {
    std::string bg;
    std::string bgm;
    std::string face;
    bool bgmLoop = true;
    double bgmVolume = -1.0;   // -1 = snapshot did not say
    std::string transMethod;   // "crossfade" / "universal" / "" when the snapshot has none
    int transMs = 0;
};

void envCues(const PsbValue* env, EnvCues& out) {
    if (!env || !env->isObject()) return;
    const PsbValue* data = env->get("data");
    if (!data || !data->isArray()) return;
    for (const auto& entry : data->arr) {
        if (!entry.isArray() || entry.size() < 3) continue;
        const std::string entryName = entry.at(0)->isString() ? entry.at(0)->s : std::string();
        const PsbValue* state = entry.at(2);
        if (!state || !state->isObject()) continue;
        if (entryName == "bgm") {
            const PsbValue* replay = state->get("replay");
            if (replay && replay->isObject()) {
                const PsbValue* f = replay->get("filename");
                if (f && f->isString()) out.bgm = f->s;
                const PsbValue* loop = replay->get("loop");
                if (loop) {
                    if (loop->kind == PsbValue::Kind::Int) out.bgmLoop = loop->i != 0;
                    else if (loop->kind == PsbValue::Kind::Double) out.bgmLoop = loop->d != 0.0;
                }
                const PsbValue* vol = replay->get("volume");
                if (vol) {
                    if (vol->kind == PsbValue::Kind::Double) out.bgmVolume = vol->d;
                    else if (vol->kind == PsbValue::Kind::Int) out.bgmVolume = (double)vol->i;
                }
            }
            continue;
        }
        const PsbValue* redraw = state->get("redraw");
        if (!redraw || !redraw->isObject()) continue;
        const PsbValue* image = redraw->get("imageFile");
        if (!image || !image->isObject()) continue;
        const PsbValue* file = image->get("file");
        if (!file || !file->isString()) continue;
        if (entryName == "stage" || entryName == "stage2" || entryName == "ev" ||
            entryName == "event") {
            out.bg = file->s;
            // The transition sits next to the image it introduces. Without it
            // the picture swaps in one frame instead of over trans.time.
            const PsbValue* trans = state->get("trans");
            if (trans && trans->isObject()) {
                const PsbValue* method = trans->get("method");
                if (method && method->isString()) out.transMethod = method->s;
                const PsbValue* t = trans->get("time");
                if (t) {
                    if (t->kind == PsbValue::Kind::Double) out.transMs = (int)t->d;
                    else if (t->kind == PsbValue::Kind::Int) out.transMs = (int)t->i;
                }
            }
        }
        if (entryName == "face" || entryName == "msgwin" ||
            file->s.find("stand") != std::string::npos)
            out.face = file->s;
    }
}

// Voice id attached to a dialogue line: texts[i][3][0].voice ("yos114_001").
// The archive stores it as voice\yos114_001.ogg.
std::string voiceOfText(const PsbValue* field3) {
    if (!field3) return "";
    const PsbValue* holder = nullptr;
    if (field3->isArray()) {
        if (field3->size() == 0) return "";
        holder = field3->at(0);
    } else {
        holder = field3;
    }
    if (!holder || !holder->isObject()) return "";
    const PsbValue* v = holder->get("voice");
    if (v && v->isString()) return v->s;
    return "";
}

// A character sprite request found in a compiled scenario.
struct SpriteRequest {
    std::string device;  // state name: "レナ" / "芳乃" — one layer per character
    std::string file;    // "芳乃.stand"
    std::string dress;   // "私服"
    std::string face;    // "04"
    std::string pose;    // "1"
    // M301：站位。原版是「每个角色一个层，层有自己的 xpos」，两人同屏靠
    // ±240 / ±180 这类对称偏移分开。以前只搬了 dress/face/pose，位置一律
    // 交给「画布居中」——两个人必然叠在同一点，谁也认不出谁。
    double x = 0.0;
    double y = 0.0;
    bool valid() const { return !file.empty(); }
    bool operator==(const SpriteRequest& o) const {
        return device == o.device && file == o.file && dress == o.dress &&
               face == o.face && pose == o.pose && x == o.x && y == o.y;
    }
    std::string encode() const {
        if (!valid()) return std::string();
        char buf[80];
        std::snprintf(buf, sizeof(buf), "%.2f|%.2f", x, y);
        return file + "|" + dress + "|" + face + "|" + pose + "|" + buf;
    }
};

// Pull the character sprite request out of a compiled scenario row.
//
// Environment changes appear in two shapes:
//   * a statement row [number, { env snapshot } , ...] whose snapshot has a
//     "data" array of [name, class, state] triples;
//   * an "envupdate" / "delayrun" command row whose payload is a list of
//     [verb, name, state] triples.
// Both nest arbitrarily deep, so the row is searched recursively and the
// last character entry wins (later commands override earlier ones).
void collectSpriteFromState(const PsbValue* state, SpriteRequest& req) {
    if (!state || !state->isObject()) return;
    const PsbValue* cls = state->get("class");
    if (cls && cls->isString() &&
        (cls->s == "character" || cls->s == "ch")) {
        const PsbValue* name = state->get("name");
        if (!name || !name->isString()) return;
        const PsbValue* redraw = state->get("redraw");
        if (!redraw || !redraw->isObject()) return;
        const PsbValue* image = redraw->get("imageFile");
        if (!image || !image->isObject()) return;
        SpriteRequest found;
        found.device = name->s;   // one layer per character, not one per scene
        const PsbValue* file = image->get("file");
        if (file && file->isString()) found.file = file->s;
        // M301：本站位 = action 里 xpos / ypos 的静态值（动画段另有时间轴，
        // 这里取「这一行上屏时的位置」）。
        const PsbValue* act = state->get("action");
        if (act && act->isArray()) {
            for (const auto& track : act->arr) {
                if (!track.isArray() || track.size() < 2) continue;
                const PsbValue* prop = track.at(0);
                const PsbValue* val = track.at(1);
                if (!prop || !prop->isString() || !val) continue;
                if (val->kind == PsbValue::Kind::Int) { if (prop->s == "xpos") found.x = (double)val->i; else if (prop->s == "ypos") found.y = (double)val->i; }
                else if (val->kind == PsbValue::Kind::Double) { if (prop->s == "xpos") found.x = val->d; else if (prop->s == "ypos") found.y = val->d; }
            }
        }
        const PsbValue* opts = image->get("options");
        if (opts && opts->isObject()) {
            const PsbValue* d = opts->get("dress");
            const PsbValue* f = opts->get("face");
            const PsbValue* p = opts->get("pose");
            if (d && d->isString()) found.dress = d->s;
            if (f && f->isString()) found.face = f->s;
            if (p && p->isString()) found.pose = p->s;
        }
        req = found;   // even when file is empty: that means "hide this device"
    }
}

void collectSpriteRecursive(const PsbValue* v, SpriteRequest& req) {
    if (!v) return;
    if (v->isArray()) {
        // A [verb, name, state] triple: the state object is the third item.
        if (v->size() >= 3) collectSpriteFromState(v->at(2), req);
        for (const auto& child : v->arr) collectSpriteRecursive(&child, req);
        return;
    }
    if (!v->isObject()) return;
    // The object itself may be a state ({ class: "character", redraw: {...} }).
    collectSpriteFromState(v, req);
    for (const auto& kv : v->obj) collectSpriteRecursive(&kv.second, req);
}

// Transition attached to a picture change. In the compiled scenario it lives
// next to the image being introduced inside an `envupdate` payload, so the
// per-line snapshot alone does not always carry it.
struct BgTrans {
    std::string method;
    int ms = 0;
};

void collectBgTransFromState(const PsbValue* state, BgTrans* out) {
    if (!state || !state->isObject() || !out) return;
    const PsbValue* name = state->get("name");
    if (!name || !name->isString()) return;
    if (name->s != "stage" && name->s != "stage2" && name->s != "ev" && name->s != "event") return;
    const PsbValue* redraw = state->get("redraw");
    if (!redraw || !redraw->isObject()) return;
    const PsbValue* image = redraw->get("imageFile");
    if (!image || !image->isObject()) return;
    const PsbValue* file = image->get("file");
    if (!file || !file->isString()) return;
    const PsbValue* trans = state->get("trans");
    if (!trans || !trans->isObject()) return;
    const PsbValue* method = trans->get("method");
    if (!method || !method->isString() || method->s.empty()) return;
    out->method = method->s;
    const PsbValue* t = trans->get("time");
    if (t) {
        if (t->kind == PsbValue::Kind::Double) out->ms = (int)t->d;
        else if (t->kind == PsbValue::Kind::Int) out->ms = (int)t->i;
    }
}

void collectBgTransRecursive(const PsbValue* v, BgTrans* out) {
    if (!v) return;
    if (v->isArray()) {
        if (v->size() >= 3) collectBgTransFromState(v->at(2), out);
        for (const auto& child : v->arr) collectBgTransRecursive(&child, out);
        return;
    }
    if (!v->isObject()) return;
    collectBgTransFromState(v, out);
    for (const auto& kv : v->obj) collectBgTransRecursive(&kv.second, out);
}

// ---- keyframe animation -------------------------------------------------
//
// Every state object can carry an `action` array of property tracks:
//
//   ["xpos", 0],                                          static value
//   ["xpos", [{"handler":"MoveAction","start":"@+50",
//              "time":300,"value":"@"}], 1]                 keyframed
//
// The real package has 14 327 MoveAction tracks (slide in/out, camera push)
// plus 314 SinAction (tremble) and 240 RandomAction. The engine used to apply
// only the static value of the last track, so every movement was a teleport.
//
// We keep one running value per (scope, property) so `from` is the value the
// layer actually shows, and encode the segment as
//   "prop,from,to,ms,kind,amp"
// (';' between segments). The platform interpolates from there.

struct AnimSegment {
    std::string scope;  // layer name: "bg" or the character device ("レナ")
    std::string prop;
    double from = 0.0;
    double to = 0.0;
    int ms = 0;
    std::string kind;   // move / sin / rand
    double amp = 0.0;   // SinAction vibration amplitude
};

double animDefault(const std::string& prop) {
    if (prop == "xpos" || prop == "ypos" || prop == "zpos") return 0.0;
    return 100.0;   // zoomx / zoomy / fade / visvalue are percentages
}

double numOf(const PsbValue* v, bool* ok) {
    if (!v) return 0.0;
    if (v->kind == PsbValue::Kind::Double) { if (ok) *ok = true; return v->d; }
    if (v->kind == PsbValue::Kind::Int) { if (ok) *ok = true; return (double)v->i; }
    if (ok) *ok = false;
    return 0.0;
}

// Delay in ms from "start" / "delay"; "@" and "@+N" both mean "as soon as the
// previous frame ends", which for a single line is simply now.
int animStartMs(const PsbValue* frame) {
    const PsbValue* start = frame->get("start");
    bool ok = false;
    double v = numOf(start, &ok);
    if (ok && v > 0) return (int)v;
    const PsbValue* delay = frame->get("delay");
    v = numOf(delay, &ok);
    if (ok && v > 0) return (int)v;
    return 0;
}

// Walk one `action` array. `last` holds the displayed value per property so
// each segment starts where the previous one stopped.
void collectAnimFromAction(const PsbValue* action, const std::string& scope,
                           std::map<std::string, double>* last,
                           std::vector<AnimSegment>* out) {
    if (!action || !action->isArray()) return;
    for (const auto& track : action->arr) {
        if (!track.isArray() || track.size() < 2) continue;
        const PsbValue* propV = track.at(0);
        if (!propV || !propV->isString()) continue;
        const std::string prop = propV->s;
        if (prop != "xpos" && prop != "ypos" && prop != "zoomx" && prop != "zoomy" &&
            prop != "fade" && prop != "visvalue")
            continue;   // leveloffset / order / zpos are not layer transforms

        const std::string key = scope + "|" + prop;
        auto cur = last->find(key);
        double from = (cur == last->end()) ? animDefault(prop) : cur->second;

        // Find the keyframe list: an array whose first element is an object
        // carrying a handler.
        const PsbValue* frames = nullptr;
        for (size_t i = 1; i < track.size(); ++i) {
            const PsbValue* el = track.at(i);
            if (el && el->isArray() && el->size() > 0 && el->at(0)->isObject()) {
                frames = el;
                break;
            }
        }
        if (!frames) {
            // Static value: remember it, no animation to play.
            bool ok = false;
            double v = numOf(track.at(1), &ok);
            if (ok) (*last)[key] = v;
            continue;
        }

        for (size_t f = 0; f < frames->size(); ++f) {
            const PsbValue* frame = frames->at(f);
            if (!frame || !frame->isObject()) continue;
            const PsbValue* handler = frame->get("handler");
            if (!handler || !handler->isString()) continue;
            bool tok = false;
            double time = numOf(frame->get("time"), &tok);
            if (!tok || time <= 0) continue;   // "wait" frames carry no time

            AnimSegment seg;
            seg.scope = scope;
            seg.prop = prop;
            seg.from = from;
            seg.ms = animStartMs(frame) + (int)time;
            seg.kind = "move";
            if (handler->s == "SinAction") seg.kind = "sin";
            else if (handler->s == "RandomAction") seg.kind = "rand";

            if (seg.kind == "sin" || seg.kind == "rand") {
                bool aok = false;
                seg.amp = numOf(frame->get("vibration"), &aok);
                seg.to = from + seg.amp;
            } else {
                bool vok = false;
                double v = numOf(frame->get("value"), &vok);
                if (!vok) continue;            // "@" / expression: leave as is
                seg.to = v;
            }
            out->push_back(seg);
            from = seg.to;                     // next frame continues from here
            (*last)[key] = seg.to;
        }
    }
}

std::string encodeAnim(const std::vector<AnimSegment>& segs) {
    std::string s;
    char buf[240];
    for (const AnimSegment& seg : segs) {
        if (!s.empty()) s += ';';
        std::snprintf(buf, sizeof(buf), "%s,%s,%.2f,%.2f,%d,%s,%.2f",
                      seg.scope.c_str(), seg.prop.c_str(), seg.from, seg.to, seg.ms,
                      seg.kind.c_str(), seg.amp);
        s += buf;
    }
    return s;
}

// Find every state with an action array inside a row and route it to its layer:
// class "stage" drives the background, otherwise the state's own device name
// (each character has its own layer, so two people on screen move separately).
void collectAnimFromState(const PsbValue* state,
                          std::map<std::string, double>* lastSprite,
                          std::map<std::string, double>* lastBg,
                          std::vector<AnimSegment>* sprite,
                          std::vector<AnimSegment>* bg) {
    if (!state || !state->isObject()) return;
    const PsbValue* action = state->get("action");
    if (!action || !action->isArray() || action->size() == 0) return;
    const PsbValue* cls = state->get("class");
    const PsbValue* name = state->get("name");
    bool isStage = (cls && cls->isString() && cls->s == "stage") ||
                   (name && name->isString() &&
                    (name->s == "stage" || name->s == "stage2" ||
                     name->s == "ev" || name->s == "event"));
    if (isStage) {
        collectAnimFromAction(action, "bg", lastBg, bg);
        return;
    }
    if (!name || !name->isString() || name->s.empty()) return;
    collectAnimFromAction(action, name->s, lastSprite, sprite);
}

void collectAnimRecursive(const PsbValue* v,
                          std::map<std::string, double>* lastSprite,
                          std::map<std::string, double>* lastBg,
                          std::vector<AnimSegment>* sprite,
                          std::vector<AnimSegment>* bg) {
    if (!v) return;
    if (v->isArray()) {
        if (v->size() >= 3) collectAnimFromState(v->at(2), lastSprite, lastBg, sprite, bg);
        for (const auto& child : v->arr)
            collectAnimRecursive(&child, lastSprite, lastBg, sprite, bg);
        return;
    }
    if (!v->isObject()) return;
    collectAnimFromState(v, lastSprite, lastBg, sprite, bg);
    for (const auto& kv : v->obj)
        collectAnimRecursive(&kv.second, lastSprite, lastBg, sprite, bg);
}

// A one-shot sound effect requested by a command row. The compiled scenario

// stores a *bare stem* ("☆抱く"); the archive keeps it as sound\<stem>.ogg.
struct SeCue {
    std::string name;
    double volume = -1.0;
};

void collectSeFromState(const PsbValue* state, std::vector<SeCue>* out) {
    if (!state || !state->isObject() || !out) return;
    const PsbValue* name = state->get("name");
    if (!name || !name->isString()) return;
    if (name->s != "se" && name->s != "se2") return;
    const PsbValue* replay = state->get("replay");
    if (!replay || !replay->isObject()) return;
    const PsbValue* file = replay->get("filename");
    if (!file || !file->isString() || file->s.empty()) return;
    SeCue cue;
    cue.name = file->s;
    const PsbValue* vol = replay->get("volume");
    if (vol) {
        if (vol->kind == PsbValue::Kind::Double) cue.volume = vol->d;
        else if (vol->kind == PsbValue::Kind::Int) cue.volume = (double)vol->i;
    }
    for (const SeCue& existing : *out)
        if (existing.name == cue.name) return;   // same row, don't double-fire
    out->push_back(cue);
}

void collectSeRecursive(const PsbValue* v, std::vector<SeCue>* out) {
    if (!v) return;
    if (v->isArray()) {
        if (v->size() >= 3) collectSeFromState(v->at(2), out);
        for (const auto& child : v->arr) collectSeRecursive(&child, out);
        return;
    }
    if (!v->isObject()) return;
    collectSeFromState(v, out);
    for (const auto& kv : v->obj) collectSeRecursive(&kv.second, out);
}

// A bare sound stem -> archive path. Names that already carry a directory or
// an extension are left alone.
std::string soundPath(const std::string& stem) {
    if (stem.empty()) return stem;
    if (stem.find('\\') != std::string::npos || stem.find('/') != std::string::npos) return stem;
    const size_t dot = stem.rfind('.');
    if (dot != std::string::npos && dot + 1 < stem.size() &&
        stem.substr(dot + 1).find('\\') == std::string::npos &&
        stem.size() - dot <= 5)
        return stem;
    return "sound\\" + stem + ".ogg";
}

std::string stripStar(const std::string& s) {
    return (!s.empty() && s[0] == '*') ? s.substr(1) : s;
}

}  // namespace

bool parsePsb(const std::vector<uint8_t>& data, PsbValue& out, std::string* err) {
    return parsePsbImpl(data, out, err);
}

bool parseScnList(const std::vector<uint8_t>& data, std::vector<ScnListEntry>& out,
                  std::string* err) {
    out.clear();
    PsbValue root;
    if (!parsePsbImpl(data, root, err)) return false;
    const PsbValue* list = root.get("list");
    if (!list || !list->isArray()) {
        if (err) *err = "场景列表没有 list 数组";
        return false;
    }
    for (const PsbValue& item : list->arr) {
        if (!item.isObject()) continue;
        ScnListEntry e;
        const PsbValue* v = item.get("storage");
        if (v && v->isString()) e.storage = v->s;
        v = item.get("target");
        if (v && v->isString()) e.target = v->s;
        v = item.get("title");
        if (v && v->isString()) e.title = v->s;
        v = item.get("textCount");
        if (v && v->kind == PsbValue::Kind::Int) e.textCount = (int)v->i;
        if (e.storage.empty()) continue;
        out.push_back(e);
    }
    return true;
}

ScnResult scnToKagScript(const std::vector<uint8_t>& data, int languageIndex,
                         const ScnResourceResolver& resolver) {
    ScnResult res;
    PsbValue root;
    if (!parsePsbImpl(data, root, &res.error)) return res;
    const PsbValue* scenes = root.get("scenes");
    if (!scenes || !scenes->isArray()) { res.error = "SCN 没有 scenes 数组"; return res; }

    int textCount = 0, choiceCount = 0, sceneCount = 0;
    KagScript& sc = res.script;

    for (const auto& scene : scenes->arr) {
        const PsbValue* texts = scene.get("texts");
        const PsbValue* selects = scene.get("selects");
        const bool hasTexts = texts && texts->isArray() && texts->size() > 0;
        const bool hasSelects = selects && selects->isArray() && selects->size() > 0;
        if (!hasTexts && !hasSelects) continue;  // skip *dummy* placeholder scenes
        ++sceneCount;

        // Scene label -> KAG label node.
        const PsbValue* labelV = scene.get("label");
        std::string label = (labelV && labelV->isString()) ? stripStar(labelV->s) : "";
        if (!label.empty()) {
            KagNode n; n.type = KagType::Label; n.text = label;
            sc.labels[label] = (int)sc.nodes.size();
            sc.nodes.push_back(n);
        }

        if (hasTexts) {
            // The compiled "lines" array carries the environment changes in
            // order. Every statement row is [number, ...] and the ones that
            // correspond to a dialogue line carry a non-null column 5 whose
            // value equals that dialogue's line number. Walking the rows in
            // order therefore lines up with the texts array one by one, and
            // the character sprite in effect at that moment is known.
            std::map<size_t, std::map<std::string, SpriteRequest>> spritePerText;
            std::map<size_t, std::vector<SeCue>> sePerText;
            std::map<size_t, BgTrans> transPerText;
            // Keyframe animation per line. Every segment names its layer
            // (device name or "bg"), so two characters each get their own
            // timeline instead of sharing one pose.
            std::map<size_t, std::string> animPerText;
            std::map<std::string, double> lastSpriteVals, lastBgVals;
            {
                const PsbValue* lines = scene.get("lines");
                if (lines && lines->isArray()) {
                    std::map<std::string, SpriteRequest> devices;
                    size_t textIndex = 0;
                    for (const auto& row : lines->arr) {
                        if (!row.isArray() || row.size() == 0) continue;
                        const PsbValue* head = row.at(0);
                        if (head && head->kind == PsbValue::Kind::Int) {
                            // A statement row: it maps to the next dialogue.
                            const PsbValue* marker = (row.size() > 5) ? row.at(5) : nullptr;
                            if (marker && marker->kind == PsbValue::Kind::Int) {
                                spritePerText[textIndex] = devices;
                                ++textIndex;
                            }
                            continue;
                        }
                        // A command row: "envupdate" / "delayrun" carry a new
                        // environment. Any character entry inside updates the
                        // sprite in effect; any "se" entry is a one-shot sound
                        // effect the player must hear before this next line.
                        if (head && head->isString() &&
                            (head->s == "envupdate" || head->s == "delayrun")) {
                            SpriteRequest req;
                            collectSpriteRecursive(&row, req);
                            if (!req.device.empty()) {
                                if (req.valid()) devices[req.device] = req;
                                else devices.erase(req.device);   // hidden
                            }
                            std::vector<SeCue> cues;
                            collectSeRecursive(&row, &cues);
                            if (!cues.empty()) {
                                auto& bucket = sePerText[textIndex];
                                for (const SeCue& c : cues) bucket.push_back(c);
                            }
                            BgTrans tr;
                            collectBgTransRecursive(&row, &tr);
                            if (!tr.method.empty()) transPerText[textIndex] = tr;

                            std::vector<AnimSegment> asp, abg;
                            collectAnimRecursive(&row, &lastSpriteVals, &lastBgVals,
                                                 &asp, &abg);
                            if (!asp.empty() || !abg.empty()) {
                                std::string& dst = animPerText[textIndex];
                                if (!dst.empty()) dst += ';';
                                dst += encodeAnim(asp);
                                if (!asp.empty() && !abg.empty()) dst += ';';
                                dst += encodeAnim(abg);
                            }
                        }
                    }
                }
            }

            size_t textIndex = 0;
            std::string lastBgm;        // dedupe: one [playbgm] per track change
            double lastBgmVolume = -1.0;
            std::string lastBg;         // dedupe: one Bg node per picture change
            std::map<std::string, SpriteRequest> emittedSprites;  // device -> shown
            int spriteCount = 0;
            std::map<std::string, std::string> lastLse;   // device -> current loop
            int seCount = 0, lseCount = 0, transCount = 0, animCount = 0;
            for (const auto& text : texts->arr) {
                if (!text.isArray() || text.size() < 3) continue;
                std::string speaker = text.at(0)->isString() ? text.at(0)->s : "";
                std::string zh = langText(text.at(2), languageIndex);
                if (zh.empty()) zh = langText(text.at(2), 1);
                if (zh.empty()) zh = langText(text.at(2), 0);
                if (zh.empty()) continue;

                EnvCues cues;
                const PsbValue* env = (text.size() > 5) ? text.at(5) : nullptr;
                envCues(env, cues);
                // Bare stems become real archive paths when a resolver is given.
                if (resolver) {
                    if (!cues.bg.empty()) { std::string r = resolver(cues.bg); if (!r.empty()) cues.bg = r; }
                    if (!cues.bgm.empty()) { std::string r = resolver(cues.bgm); if (!r.empty()) cues.bgm = r; }
                    if (!cues.face.empty()) { std::string r = resolver(cues.face); if (!r.empty()) cues.face = r; }
                }
                if (!cues.bg.empty() && cues.bg != lastBg) {
                    BgTrans tr;
                    tr.method = cues.transMethod;
                    tr.ms = cues.transMs;
                    auto it = transPerText.find(textIndex);
                    if (it != transPerText.end()) tr = it->second;
                    KagNode n; n.type = KagType::Bg; n.storage = cues.bg;
                    n.transMethod = tr.method; n.transMs = tr.ms;
                    sc.nodes.push_back(n);
                    lastBg = cues.bg;
                    if (!tr.method.empty() && tr.ms > 0) ++transCount;
                }
                // Music: the snapshot repeats the current track on every line,
                // so only emit when it actually changes (otherwise the track
                // would restart on each click). Loop and volume come straight
                // from the snapshot instead of being assumed.
                if (!cues.bgm.empty() && cues.bgm != lastBgm) {
                    KagNode n; n.type = KagType::Meta;
                    n.audioVerb = "playbgm";
                    n.audioStorage = cues.bgm;
                    n.audioLoop = cues.bgmLoop;
                    n.audioVolume = cues.bgmVolume;
                    sc.nodes.push_back(n);
                    lastBgm = cues.bgm;
                    lastBgmVolume = cues.bgmVolume;
                } else if (!cues.bgm.empty() && cues.bgmVolume >= 0.0 &&
                           cues.bgmVolume != lastBgmVolume) {
                    KagNode n; n.type = KagType::Meta;
                    n.audioVerb = "bgmvolume";
                    n.audioVolume = cues.bgmVolume;
                    sc.nodes.push_back(n);
                    lastBgmVolume = cues.bgmVolume;
                }
                // Voice: the line's voice id is a bare stem; the archive keeps
                // it under voice\*.ogg, so resolve then emit a [playvoice].
                std::string voice = voiceOfText(text.size() > 3 ? text.at(3) : nullptr);
                if (!voice.empty()) {
                    std::string path = voice;
                    if (resolver) {
                        std::string r = resolver(voice);
                        if (!r.empty()) path = r;
                        // M18：resolver 只认 archive 里的真实路径，语音包按
                        // 「voice/<id>.ogg」存放；解析不到时补全成这条约定路径，
                        // 否则平台拿到的是裸名 "gen005_055"（没有扩展名、
                        // 没有目录），真机上根本打不开文件 —— 听得见字，
                        // 放不出声。
                        else path = "voice/" + voice + ".ogg";
                    }
                    KagNode n; n.type = KagType::Meta;
                    n.audioVerb = "playvoice";
                    n.audioStorage = path;
                    sc.nodes.push_back(n);
                }
                // One-shot sound effects that the command rows asked for
                // between the previous line and this one. Without these the
                // game is silent apart from music and voices: doors, footsteps,
                // rain and every "clack" of the UI live here.
                {
                    auto it = sePerText.find(textIndex);
                    if (it != sePerText.end()) {
                        for (const SeCue& cue : it->second) {
                            std::string path = soundPath(cue.name);
                            if (resolver) {
                                std::string r = resolver(path);
                                if (!r.empty()) path = r;
                            }
                            KagNode n; n.type = KagType::Meta;
                            n.audioVerb = "playse";
                            n.audioStorage = path;
                            n.audioVolume = cue.volume;
                            sc.nodes.push_back(n);
                            ++seCount;
                        }
                    }
                }

                // Ambient loops: `lse` / `lse2` / `lse3` are separate devices and
                // keep sounding until the snapshot clears them. Only a change
                // starts or stops one, otherwise the loop would restart on
                // every click.
                if (env) {
                    const PsbValue* data = env->get("data");
                    if (data && data->isArray()) {
                        for (const auto& entry : data->arr) {
                            if (!entry.isArray() || entry.size() < 3) continue;
                            const PsbValue* dev = entry.at(0);
                            if (!dev->isString() || dev->s.rfind("lse", 0) != 0) continue;
                            const PsbValue* state = entry.at(2);
                            if (!state->isObject()) continue;
                            const PsbValue* replay = state->get("replay");
                            std::string file;
                            double vol = -1.0;
                            if (replay && replay->isObject()) {
                                const PsbValue* f = replay->get("filename");
                                if (f && f->isString()) file = f->s;
                                const PsbValue* v = replay->get("volume");
                                if (v) {
                                    if (v->kind == PsbValue::Kind::Double) vol = v->d;
                                    else if (v->kind == PsbValue::Kind::Int) vol = (double)v->i;
                                }
                            }
                            std::string& last = lastLse[dev->s];
                            if (!file.empty() && file != last) {
                                std::string path = soundPath(file);
                                if (resolver) {
                                    std::string r = resolver(path);
                                    if (!r.empty()) path = r;
                                }
                                KagNode n; n.type = KagType::Meta;
                                n.audioVerb = "play" + dev->s;   // playlse / playlse2 ...
                                n.audioStorage = path;
                                n.audioVolume = vol;
                                n.audioLoop = true;
                                sc.nodes.push_back(n);
                                last = file;
                                ++lseCount;
                            } else if (file.empty() && !last.empty()) {
                                KagNode n; n.type = KagType::Meta;
                                n.audioVerb = "stop" + dev->s;   // stoplse / stoplse2 ...
                                sc.nodes.push_back(n);
                                last.clear();
                                ++lseCount;
                            }
                        }
                    }
                }

                // The character sprites in effect for this line: one layer per
                // device, emitted only when that device changed (two people on
                // screen must not be composited into a single image).
                const auto& want = spritePerText[textIndex];
                for (const auto& kv : want) {
                    auto prev = emittedSprites.find(kv.first);
                    if (prev != emittedSprites.end() && prev->second == kv.second) continue;
                    KagNode n; n.type = KagType::Image;
                    n.layer = kv.first;
                    n.storage = kv.second.file;
                    n.spriteParams = kv.second.encode();
                    sc.nodes.push_back(n);
                    emittedSprites[kv.first] = kv.second;
                    ++spriteCount;
                }
                for (auto it = emittedSprites.begin(); it != emittedSprites.end();) {
                    if (want.find(it->first) == want.end()) {
                        // Device left the scene: tell the platform to hide it.
                        KagNode n; n.type = KagType::Image;
                        n.layer = it->first; n.spriteParams = "hide";
                        sc.nodes.push_back(n);
                        it = emittedSprites.erase(it);
                        ++spriteCount;
                    } else {
                        ++it;
                    }
                }
                ++textIndex;
                if (!cues.face.empty() && want.empty()) {
                    KagNode n; n.type = KagType::Image; n.storage = cues.face; n.layer = "0";
                    sc.nodes.push_back(n);
                }

                // Keyframe animation that belongs to this line: slide-in,
                // camera push, tremble. Each segment names its own layer.
                auto itA = animPerText.find(textIndex - 1);
                if (itA != animPerText.end() && !itA->second.empty()) {
                    KagNode an; an.type = KagType::Anim; an.layer = "sprite";
                    an.text = itA->second;
                    sc.nodes.push_back(an);
                    ++animCount;
                }

                KagNode n;
                n.type = speaker.empty() ? KagType::Narr : KagType::Say;
                n.who = speaker; n.text = zh;
                sc.nodes.push_back(n);
                ++textCount;
            }
            res.seCues += seCount;
            res.lseCues += lseCount;
            res.transCues += transCount;
            res.animCues += animCount;
            res.spriteCues += spriteCount;
        }

        if (hasSelects) {
            KagNode choice; choice.type = KagType::Choice;
            for (const auto& sel : selects->arr) {
                if (!sel.isObject()) continue;
                std::string text = langText(sel.get("language"), languageIndex);
                if (text.empty()) text = langText(sel.get("language"), 1);
                if (text.empty()) {
                    const PsbValue* t = sel.get("text");
                    if (t && t->isString()) text = t->s;
                }
                const PsbValue* tgt = sel.get("target");
                std::string target = (tgt && tgt->isString()) ? tgt->s : "";
                if (text.empty() || target.empty()) continue;
                // KagRuntime::resolveLabel strips '*', but settle()'s Jump
                // guard requires target[0]=='*'; keep the star from SCN data.
                choice.options.push_back({text, target});
                ++choiceCount;
            }
            if (!choice.options.empty()) sc.nodes.push_back(choice);
        }

        const PsbValue* nexts = scene.get("nexts");
        if (nexts && nexts->isArray()) {
            for (const auto& nx : nexts->arr) {
                if (!nx.isObject()) continue;
                const PsbValue* t = nx.get("target");
                if (!t || !t->isString() || t->s.empty()) continue;
                // settle() requires Jump.target to start with '*'.
                KagNode n; n.type = KagType::Jump; n.target = t->s;
                sc.nodes.push_back(n);
                break;  // one transition per scene; following jumps are unreachable
            }
        }
    }

    // Terminal end marker so settle() stops cleanly.
    KagNode end; end.type = KagType::End; sc.nodes.push_back(end);

    res.ok = !sc.nodes.empty();
    res.sceneCount = sceneCount;
    res.textCount = textCount;
    res.choiceCount = choiceCount;
    if (!res.ok) res.error = "翻译后没有可用节点";
    return res;
}

namespace {

std::string KgQuote(const std::string& s) { return "\"" + s + "\""; }

// 文本里的 [ ] 会被 KAG 当标签起止；换成全角，保证一个字都不丢。
std::string KgEscape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '[') o += "\xEF\xBC\xBB";
        else if (c == ']') o += "\xEF\xBC\xBD";
        else if (c == '\r') continue;
        else if (c == '\n') o += " ";
        else o += c;
    }
    return o;
}

}  // namespace

std::string kagScriptToTextRange(const KagScript& sc, size_t from, size_t to) {
    std::string out;
    const size_t cnt = sc.nodes.size();
    const size_t begin = (from > cnt) ? cnt : from;
    const size_t end = (to > cnt) ? cnt : to;
    for (size_t idx = begin; idx < end; ++idx) {
        const auto& n = sc.nodes[idx];
        // M17：**音频先于对白**。以前整段转换根本没输出过 audioVerb ——
        // 181 句的 [playvoice]、全部 bgm/se 都被静默丢了，玩家只看得见字，
        // 听不到一句。cue 挂在 Meta 上，也可能挂在 Say 上，所以在这里统一发。
        if (!n.audioVerb.empty() && !n.audioStorage.empty()) {
            // .scn 的音频设备名会拼出 playlse / playlse2 / stoplse …（"lse" 是
            // 本地 SE 设备）。KAG 只认 playse / stopse，这里统一归一，别让
            // 一个设备名把整条剧情链掐断（上一版就是这么断在 playlse 上的）。
            std::string verb = n.audioVerb;
            if (verb.compare(0, 6, "playls") == 0) verb = "playse";
            else if (verb.compare(0, 6, "stopls") == 0) verb = "stopse";
            else if (verb.compare(0, 6, "playvo") == 0) verb = "playvoice";
            else if (verb.compare(0, 6, "stopvo") == 0) verb = "stopvoice";
            out += "[" + verb + " storage=" + KgQuote(n.audioStorage);
            if (n.audioVolume >= 0)
                out += " volume=" + std::to_string((int)(n.audioVolume + 0.5));
            if (n.audioLoop) out += " loop=1";
            if (n.audioFadeMs > 0) out += " time=" + std::to_string(n.audioFadeMs);
            out += "]\n";
        }
        switch (n.type) {
        // M260：**通用标签必须落盘**。parseKag 把不认识的标签统一收成
        // `KagType::Meta`，text 里存的是原样 `[body]`；可这个 switch 只有
        // `case Label/Choice/...`，Meta 落到 `default: break;` —— 于是这些
        // 标签在喂给 KAG 的分段文本里**凭空消失**。真包 `scenario/start.ks`
        // 的正文入口 `[ゲーム開始 storage="001・…ks"]` 正是这样被吞掉的：
        // 22 个节点一口气跑完、`_scnSegEnd=1`、正文永远不开始。
        case KagType::Meta:
            if (n.audioVerb.empty() && !n.text.empty() && n.text[0] == '[')
                out += n.text + "\n";
            break;
        case KagType::Label:
            out += "*" + n.text + "\n";
            break;
        // M26：选项菜单。以前 Choice 节点在文本转换里**没有任何分支** ——
        // 整段 switch 里根本没有 `case Choice`，选项被静默丢掉，剧情
        // 只能按「什么都不选」往下走。这里输出成
        //     [select "选项文字" "*目标标签" ...]
        // 选项文字与目标都成对出现，宿主侧只切引号内内容即可还原。
        case KagType::Choice: {
            if (n.options.empty()) break;
            out += "[select";
            for (const auto &o : n.options) {
                out += " " + KgQuote(KgEscape(o.text));
                out += " " + KgQuote(o.target);
            }
            out += "]\n";
            break;
        }
        case KagType::Bg:
            // .scn 里的背景名是**游戏自己的图鉴名**（「画面_黒」「朝武_自室m」），
            // 和 data.xp3 里的文件名不是一回事 —— 名字映射是下一步（M4z）。
            // 这里照样写成 [bg]，让它在链路上走一遍：解不出来只是没有图，
            // 不会掐断对白（decodeImage 失败只记 imageError）。
            out += "[bg";
            if (!n.storage.empty()) out += " storage=" + KgQuote(n.storage);
            // M260：**bg 不带 time/trans**。
            // 带 time 的 [bg] 会走进 KAGEnvImage.checkTrans → KAGEnvironment.
            // setupTrans → KAGEnvBase.addAction，这条链在我们骨架上必抛
            // 「致命的なエラー」（__scn_seg.ks:63），而且一抛就把整段剧本杀掉：
            // 进正文后 17 帧全是白屏、dialogLines 恒 0，根因就在这里。
            // 转场只是视觉效果，硬切不影响「画面/文字正确」。
            // M296：**默认改成开**。M295 那轮实测过：转场真的走起来之后，
            // transCalls>5、REALSCN 整本 181 句喂到底、REALSCNTAP 400 下推进
            // 136 帧（M292 换 TapAt 之后才成立，之前「推不动」是判据在用帧钟
            // 冒充点击）。整跑 89 个 M2h 场景 0 FAIL、真切片 86 帧判据 0 FAIL、
            // 对白一路走到 74 行 —— 也就是说 addAction 这条历史死路已经通了。
            // 想回到硬切做对照，用 GALBOX_NOTRANS=1（GALBOX_TRANS 保留兼容，
            // 显式打开也仍然算开）。
            if (!std::getenv("GALBOX_NOTRANS")) {
                if (n.transMs > 0) out += " time=" + std::to_string(n.transMs);
                if (!n.transMethod.empty()) out += " trans=" + n.transMethod;
            }
            out += "]\n";
            break;
        case KagType::Say:
            // 真实 .scn 的文本本身就带「…」（ScnEngine 只把说话人拆出来），
            // 再包一层就是「」套「」。
            // M13 试过在这后面挂等待点（[s]/[l]/[wait]/自建标签 + 返回 -4），
            // 结论是**宿主侧验不了**：Conductor 的 timerCallback 是同步
            // for(;;)，-4（本帧到此为止）要靠 oneshot 在下一次 tick 重触发，
            // 而同步泵里 oneshot 不会重触发 —— 剧情照样一口气跑到尾。
            // 真机有事件循环才成立，所以这里先不加标签，等 iOS 能编译再验。
            out += KgEscape(n.who) + KgEscape(n.text) + "\n";
            break;
        case KagType::Narr:
            out += KgEscape(n.text) + "\n";
            break;
        case KagType::Image: {
            if (n.storage.empty()) break;
            // M124：`@image layer=base`（整图贴到 base 层：消息框边框、事件 CG、
            // 背景）以前**一律**被改写成 [fg ... dress/face]，也就是当成一条
            // 立绘 —— 名字对不上就静默丢掉，屏幕上永远没有图，imageDecoded
            // 恒 0，失败计数也是 0（看不出问题）。带 spriteParams 或来自
            // `@fg` 的才是立绘，其余按原 layer 还原成 [image]。
            if (!n.spriteTag && n.spriteParams.empty()) {
                out += "[image storage=" + KgQuote(n.storage);
                if (!n.layer.empty()) out += " layer=" + KgQuote(n.layer);
                out += "]\n";
                break;
            }
            out += "[fg storage=" + KgQuote(n.storage);
            // M278：`spriteParams` 是 `file|dress|face|pose` 四段
            // （SpriteRequest::encode）。原来只按**第一个**竖线切一刀，
            // 于是 dress 里塞着 `私服|04|2`、face 是空的，选出来的永远是
            // 兜底姿势。四段全部拆开，`pose` 决定用哪一套原画。
            std::string sp = n.spriteParams;
            std::vector<std::string> parts;
            {
                std::string cur;
                for (char ch : sp) {
                    if (ch == '|') { parts.push_back(cur); cur.clear(); }
                    else cur.push_back(ch);
                }
                parts.push_back(cur);
            }
            if (std::getenv("GALBOX_SPDBG"))
                std::fprintf(stderr, "[sp] params=[%s] parts=%zu storage=%s\n",
                             sp.c_str(), parts.size(), n.storage.c_str());
            // 真包实测是 `dress|face` 两段（`私服|04`）；另一条产生路径
            // （SpriteRequest::encode）前面还有一段 file。两种都吃：
            // 第一段像文件名（含 `.stand` 或 `/`）就整体右移一格。
            std::size_t base = 0;
            if (!parts.empty() && (parts[0].find(".stand") != std::string::npos ||
                                   parts[0].find('/') != std::string::npos))
                base = 1;
            const std::string dress = parts.size() > base ? parts[base] : std::string();
            const std::string face  = parts.size() > base + 1 ? parts[base + 1] : std::string();
            const std::string pose  = parts.size() > base + 2 ? parts[base + 2] : std::string();
            const std::string xs    = parts.size() > base + 3 ? parts[base + 3] : std::string();
            const std::string ys    = parts.size() > base + 4 ? parts[base + 4] : std::string();
            if (!dress.empty()) out += " dress=" + dress;
            if (!face.empty()) out += " face=" + face;
            if (!pose.empty()) out += " pose=" + pose;
            // M301：站位（相对窗口中心的像素偏移，来自角色的 xpos/ypos）
            if (!xs.empty()) out += " left=" + xs;
            if (!ys.empty()) out += " top=" + ys;
            out += " time=0]\n";
            break;
        }
        case KagType::Jump:
            if (!n.target.empty()) out += "[jump target=" + n.target + "]\n";
            break;
        case KagType::End:
            out += "[s]\n";
            break;
        default:
            break;
        }
    }
    return out;
}

// M14：分段取文本。剧情要「点一下走一句」，就得按句切片进 KAG ——
// kag.process 是同步跑到底的。
std::string kagScriptToText(const KagScript& sc) {
    return kagScriptToTextRange(sc, 0, sc.nodes.size());
}

}  // namespace galbox
