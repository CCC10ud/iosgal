// Verify the character-sprite tables against the real game archive.
//
// usage: sprite_test <data.xp3> <character.stand> <dress> <face> [...]
//
// The layer tables are located inside the archive by the loader, then every
// selected layer file is read back to prove the paths are real.
#include "XP3Archive.hpp"
#include "CharacterSprite.hpp"
#include "SpriteLoader.hpp"
#include <cstdio>
#include <string>
#include <vector>

static int g_fail = 0;

static void expect(bool cond, const char* what) {
    if (cond) { std::printf("PASS %s\n", what); }
    else { std::printf("FAIL %s\n", what); ++g_fail; }
}

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: sprite_test <xp3> <stand> <dress> <face> [...]\n");
        return 2;
    }
    galbox::XP3Archive ar;
    std::string err;
    if (!ar.open(argv[1], &err)) { std::printf("open: %s\n", err.c_str()); return 1; }
    std::printf("archive entries=%zu\n", ar.count());

    const std::string standPath = argv[2];
    const std::string dress = argv[3];

    galbox::SpriteSheet sheet;
    bool loaded = galbox::loadSpriteSheet(ar, standPath, sheet, &err);
    expect(loaded, "三表加载成功");
    if (!loaded) { std::printf("  error: %s\n", err.c_str()); return 1; }
    std::printf("  canvas=%dx%d layers=%zu index=%zu dir=%s stem=%s\n",
                sheet.canvasWidth, sheet.canvasHeight, sheet.layers.size(),
                sheet.index.size(), sheet.dirPath.c_str(), sheet.fileStem.c_str());
    expect(sheet.canvasWidth > 0 && sheet.canvasHeight > 0, "画布尺寸已解析");
    expect(sheet.layers.size() > 10, "图层表已解析");
    expect(sheet.index.size() > 20, "索引表已解析");

    for (int i = 4; i < argc; ++i) {
        std::vector<galbox::SpritePiece> pieces;
        std::string serr;
        if (!galbox::spriteLayersFor(ar, standPath, dress, argv[i], pieces, &serr)) {
            std::printf("  select(%s,%s) 失败: %s\n", dress.c_str(), argv[i], serr.c_str());
            expect(false, "选层成功");
            continue;
        }
        int found = 0;
        for (const auto& p : pieces) {
            std::vector<uint8_t> bytes;
            std::string rerr;
            bool okRead = ar.read(p.archivePath, bytes, &rerr);
            if (okRead) ++found;
            std::printf("  select(%s,%s) layer %d '%s' %dx%d at (%d,%d) -> %s [%s]\n",
                        dress.c_str(), argv[i], p.layerId, p.layerName.c_str(),
                        p.width, p.height, p.left, p.top, p.archivePath.c_str(),
                        okRead ? ("read " + std::to_string(bytes.size()) + "B").c_str() : "MISSING");
        }
        std::printf("  => select(%s,%s) %zu 层，%d 层可在包内读到\n",
                    dress.c_str(), argv[i], pieces.size(), found);
        expect(found == (int)pieces.size() && !pieces.empty(),
               "选出的每一层都能从包内读到");
    }
    expect(g_fail == 0, "全部检查通过");
    return g_fail == 0 ? 0 : 1;
}
