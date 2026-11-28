// End-to-end harness for the SCN -> KagScript -> resource path -> bytes
// chain, run against the real game archive locally.
//
// This is the exact path the iOS app takes:
//   scn bytes -> ScnEngine::scnToKagScript(resolver=archive.resolveResource)
//             -> KagScript nodes carry real archive paths
//             -> archive.read(path) yields the WebP bytes UIImage will decode.
//
// usage: scn_e2e <data.xp3> <scene.scn> [langIndex]
#include "XP3Archive.hpp"
#include "ScnEngine.hpp"
#include "KagEngine.hpp"
#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: scn_e2e <xp3> <scn> [lang]\n");
        return 2;
    }
    int lang = (argc >= 4) ? std::atoi(argv[3]) : 2;

    galbox::XP3Archive ar;
    std::string err;
    if (!ar.open(argv[1], &err)) { std::fprintf(stderr, "open: %s\n", err.c_str()); return 1; }
    std::printf("archive entries=%zu\n", ar.count());

    std::vector<uint8_t> scnBytes;
    if (!ar.read(argv[2], scnBytes, &err)) {
        std::fprintf(stderr, "read scn: %s\n", err.c_str());
        return 1;
    }
    std::printf("scn bytes=%zu\n", scnBytes.size());

    galbox::ScnResult res = galbox::scnToKagScript(
        scnBytes, lang, [&](const std::string &bare) { return ar.resolveResource(bare); });
    if (!res.ok) { std::fprintf(stderr, "translate: %s\n", res.error.c_str()); return 1; }
    std::printf("scenes=%d texts=%d choices=%d nodes=%zu\n",
                res.sceneCount, res.textCount, res.choiceCount, res.script.nodes.size());

    // Walk the translated nodes and resolve every storage reference.
    int bgSeen = 0, imgSeen = 0, bgOk = 0, imgOk = 0, webpOk = 0;
    for (const galbox::KagNode &n : res.script.nodes) {
        if (n.type != galbox::KagType::Bg && n.type != galbox::KagType::Image) continue;
        bool isBg = (n.type == galbox::KagType::Bg);
        if (isBg) ++bgSeen; else ++imgSeen;
        if (n.storage.empty()) { std::printf("  %s: EMPTY storage\n", isBg ? "bg" : "img"); continue; }
        std::vector<uint8_t> bytes;
        if (!ar.read(n.storage, bytes, &err)) {
            std::printf("  %s: %s -> READ FAIL (%s)\n", isBg ? "bg" : "img", n.storage.c_str(), err.c_str());
            continue;
        }
        bool isWebP = bytes.size() > 12 && bytes[0]=='R' && bytes[1]=='I' && bytes[2]=='F' && bytes[3]=='F'
                      && bytes[8]=='W' && bytes[9]=='E' && bytes[10]=='B' && bytes[11]=='P';
        if (isBg) ++bgOk; else ++imgOk;
        if (isWebP) ++webpOk;
        std::printf("  %s: %s -> %zu bytes webp=%d\n",
                    isBg ? "bg" : "img", n.storage.c_str(), bytes.size(), isWebP ? 1 : 0);
    }
    std::printf("bg resolved %d/%d, img resolved %d/%d, webp payloads %d\n",
                bgOk, bgSeen, imgOk, imgSeen, webpOk);

    // Run the runtime over the translated script and report the first steps.
    galbox::KagRuntime rt;
    if (!rt.load(res.script, &err)) { std::fprintf(stderr, "runtime load: %s\n", err.c_str()); return 1; }
    for (int i = 0; i < 8; ++i) {
        galbox::Step s = rt.advance();
        std::printf("  step %d: type=%d who=%s text=%s bg=%s\n", i, (int)s.type,
                    s.who.empty() ? "-" : s.who.c_str(),
                    s.text.substr(0, 40).c_str(),
                    s.storage.empty() ? "-" : s.storage.c_str());
        if (s.type == galbox::StepType::Error) break;
    }
    return (bgSeen > 0 && bgOk == bgSeen) ? 0 : 3;
}
