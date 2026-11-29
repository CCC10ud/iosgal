#include "SliLoop.hpp"

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace galbox {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && isSpace(s[b])) ++b;
    while (e > b && isSpace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

// "From=8188060" -> ("From", "8188060"). Quotes are stripped from the value.
bool splitPair(const std::string& text, std::string* key, std::string* value) {
    const size_t eq = text.find('=');
    if (eq == std::string::npos) return false;
    *key = trim(text.substr(0, eq));
    std::string v = trim(text.substr(eq + 1));
    if (v.size() >= 2 && (v[0] == '\'' || v[0] == '"') && v.back() == v[0])
        v = v.substr(1, v.size() - 2);
    *value = v;
    return !key->empty();
}

bool parseI64(const std::string& text, int64_t* out) {
    if (text.empty()) return false;
    errno = 0;
    long long v = std::strtoll(text.c_str(), nullptr, 10);
    if (errno != 0) return false;
    *out = (int64_t)v;
    return true;
}

}  // namespace

bool parseSliLoop(const uint8_t* text, size_t size, SliLoop* out) {
    if (!out) return false;
    out->found = false;
    out->from = out->to = 0;
    out->smooth = false;
    out->condition.clear();
    if (!text || size == 0) return false;

    std::string body(reinterpret_cast<const char*>(text), size);

    // Walk every "Link" keyword and inspect the braces that follow it.
    size_t at = 0;
    while ((at = body.find("Link", at)) != std::string::npos) {
        // Must not match "Linkage"/"LinkedTo": require a space or '{' next.
        size_t after = at + 4;
        if (after < body.size() && !isSpace(body[after]) && body[after] != '{') {
            at = after;
            continue;
        }
        const size_t open = body.find('{', after);
        if (open == std::string::npos) break;
        const size_t close = body.find('}', open);
        if (close == std::string::npos) break;

        SliLoop link;
        bool hasFrom = false, hasTo = false;
        std::string block = body.substr(open + 1, close - open - 1);
        size_t p = 0;
        while (p <= block.size()) {
            const size_t semi = block.find(';', p);
            const std::string item =
                block.substr(p, (semi == std::string::npos ? block.size() : semi) - p);
            std::string key, value;
            if (splitPair(item, &key, &value)) {
                if (key == "From") hasFrom = parseI64(value, &link.from) || hasFrom;
                else if (key == "To") hasTo = parseI64(value, &link.to) || hasTo;
                else if (key == "Smooth") link.smooth = (value == "True" || value == "true");
                else if (key == "Condition") link.condition = value;
            }
            if (semi == std::string::npos) break;
            p = semi + 1;
        }
        at = close + 1;

        // A conditional link only applies when the game's variable matches;
        // "eq" with the default RefValue=0/CondVar=0 is always taken, and is
        // what all 48 BGM files use. Anything else is skipped rather than
        // guessed at.
        if (!hasFrom || !hasTo) continue;
        if (!link.condition.empty() && link.condition != "eq") continue;
        if (link.from < 0 || link.to < 0) continue;
        if (link.from <= link.to) continue;  // not an intro/loop layout
        link.found = true;
        *out = link;
        return true;
    }
    return false;
}

}  // namespace galbox
