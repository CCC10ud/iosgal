// GalBox Native Engine - PSB/SCN compiled-scenario reader and translator.
// Reads Kirikiri compiled scenario files (plain PSB v2/v3/v4, no XOR key needed
// for the game's unencrypted scn\*.scn) and translates the parts a KAG player
// needs into a KagScript that KagRuntime can execute directly.
//
// This is the C++ counterpart of tools/psb_scn.py + tools/scn2script.py.
// It deliberately does NOT parse raw `lines` (compiler bytecode): research
// showed texts/selects/nexts carry everything a vertical-slice player needs.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "KagEngine.hpp"

namespace galbox {

// A generic PSB value. Only the types the SCN schema uses are represented.
struct PsbValue {
    enum class Kind { Null, Bool, Int, Double, Str, Array, Object, Resource };
    Kind kind = Kind::Null;
    bool b = false;
    int64_t i = 0;
    double d = 0;
    std::string s;                       // string (utf-8) or resource name
    std::vector<PsbValue> arr;
    std::vector<std::pair<std::string, PsbValue>> obj;

    bool isNull() const { return kind == Kind::Null; }
    bool isArray() const { return kind == Kind::Array; }
    bool isObject() const { return kind == Kind::Object; }
    bool isString() const { return kind == Kind::Str; }
    const PsbValue* get(const std::string& key) const;
    const PsbValue* at(size_t idx) const;
    size_t size() const;
};

// Resolves a bare resource name from a compiled scenario ("空_青空", "bgm10")
// to the real archive path ("bgimage\空_青空.png"). Returns an empty string
// when the resource cannot be found. Mirrors XP3Archive::resolveResource.
using ScnResourceResolver = std::function<std::string(const std::string&)>;

struct ScnResult {
    bool ok = false;
    std::string error;
    KagScript script;
    int sceneCount = 0;      // scenes that actually carried texts/selects
    int textCount = 0;       // dialogue lines translated
    int choiceCount = 0;     // select choices translated
    int seCues = 0;          // one-shot sound effects emitted ([playse])
    int lseCues = 0;         // ambient loop starts/stops emitted (lse/lse2/lse3)
    int transCues = 0;       // background changes that carry a transition
    int animCues = 0;        // keyframed sprite/background animations emitted
    int spriteCues = 0;      // per-device sprite show/hide events emitted
};

// Parse a raw PSB/SCN blob and translate it into an executable KagScript.
// languageIndex selects the dialogue variant (0=JP, 1=EN, 2=zh-CN, 3=zh-TW).
// When `resolver` is given, background / character / music names are mapped
// through it so the resulting nodes carry archive paths instead of bare stems.
ScnResult scnToKagScript(const std::vector<uint8_t>& data, int languageIndex = 2,
                         const ScnResourceResolver& resolver = nullptr);

// M4y：把翻好的节点写回一份 KAG 文本，交给**真正跑 KAG 的那条链路**执行。
// 只写剧本语义（label / bg / 对白 / 跳转 / 终止）：音频、转场、立绘摆放各有
// 自己的里程碑，这里不塞半成品指令，免得把播放链打歪。
std::string kagScriptToText(const KagScript& sc);
// M14：按节点区间取文本 —— 「点一下走一句」要一片一片地喂给 KAG。
std::string kagScriptToTextRange(const KagScript& sc, size_t from, size_t to);

// Parse only (for diagnostics): returns the root PsbValue on success.
bool parsePsb(const std::vector<uint8_t>& data, PsbValue& out, std::string* err);

// One entry of the compiled scenario catalogue ("scenelist.scn").
struct ScnListEntry {
    std::string storage;    // scenario file, e.g. "114・芳乃－ＥＰver1.01.ks"
    std::string target;     // label to start at, e.g. "*com_part_1"
    std::string title;      // chapter title, e.g. "chapter１-1"
    int textCount = 0;      // dialogue lines in that scene
    std::string archivePath; // resolved archive path of the .scn (via resolver)
};

// Parse a compiled scenario catalogue ("scenelist.scn"). The file holds a
// "list" array whose items carry storage / target / title / textCount.
bool parseScnList(const std::vector<uint8_t>& data, std::vector<ScnListEntry>& out,
                  std::string* err);

}  // namespace galbox
