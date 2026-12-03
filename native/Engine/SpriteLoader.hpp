// GalBox Native Engine - character sprite loader (see SpriteLoader.cpp).
#pragma once
#include <string>
#include <vector>

#include "CharacterSprite.hpp"

namespace galbox {

class XP3Archive;

// Locate the three table files for a character inside the archive and parse
// them. `standName` is the archive path of the .stand file, e.g.
// "fgimage\\芳乃.stand".
bool loadSpriteSheet(XP3Archive& archive, const std::string& standName,
                     SpriteSheet& sheet, std::string* err);

// Load the tables and pick the layers for one (dress, face) combination.
// The returned pieces carry the archive path of every image to blend.
// M6：把 ".stand" 名换成 KAG 侧的 storage 基名（"<dir>/<stem>"，例如
// "fgimage/３ムラサメ/ムラサメa"）。KAG 的 [fg] 就是拿这个基名再拼
// "_0.txt" / "_0_<id>.tlg"，所以这一步是「剧情立绘」和「层表拼合」之间的桥。
bool standSpriteBase(XP3Archive& archive, const std::string& standName,
                     std::string* out, std::string* err);

bool spriteLayersFor(XP3Archive& archive, const std::string& standName,
                     const std::string& dress, const std::string& face,
                     std::vector<SpritePiece>& out, std::string* err);

}  // namespace galbox
