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
bool spriteLayersFor(XP3Archive& archive, const std::string& standName,
                     const std::string& dress, const std::string& face,
                     std::vector<SpritePiece>& out, std::string* err);

}  // namespace galbox
