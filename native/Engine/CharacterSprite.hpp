// GalBox Native Engine - character sprite (立绘) composition tables.
//
// Kirikiri games store a character sprite as three cooperating files inside
// the archive:
//
//   fgimage\<name>.stand          TJS script (UTF-16LE) describing the base
//                                 artwork per "dress" variant:
//                                     %[ filename:'芳乃a', xoffset:32,
//                                         yoffset:180, leveloffset:[...], ],
//   fgimage\<dir>\<base>_<n>.txt  layer table (TSV): name / left / top /
//                                 width / height / visible / layer_id /
//                                 group_layer_id. Row 2 holds the canvas size.
//   fgimage\<name>a_info.txt      authoritative index: which layers a given
//                                 (dress, face) combination selects:
//                                     face 04   base 表情/きょとん
//                                     face 04h  base 表情/きょとん
//                                     face 04h  base 頬
//                                     dress 私服 diff 1 私服
//                                     dress 私服 diff 1 髪かぶせ
//
// Each selected layer is a separate image file named "<base>_<variant>_<id>.tlg"
// (or .png); the numeric id is the layer_id column. The images are extended
// WebP (RIFF/VP8X/ALPH/VP8) and their pixel size equals the table's
// width/height.
//
// This module parses the three tables and reports which layers to composite
// and where. Pixel blending is done by the platform (CoreGraphics on iOS).
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace galbox {

// One row of the layer table (the .txt file).
struct SpriteLayer {
    std::string name;
    std::string group;      // group_layer_id as text ("" = standalone)
    int layerId = 0;
    int left = 0, top = 0;
    int width = 0, height = 0;
    bool visible = false;
};

// One row of the index file (the _info.txt file).
struct SpriteIndexRow {
    std::string kind;       // "face" or "dress"
    std::string key;        // "04", "04h", "私服"
    std::string sub;        // "base" / "diff"
    std::string value;      // "1" / "2" for dress, "" for face
    std::string layerName;  // "きょとん", "smile", "私服" ...
    std::string groupName;  // "表情", "表情（追加）", "涙あり" ...
};

// A layer that must be drawn, with its placement on the canvas.
struct SpritePiece {
    int layerId = 0;
    std::string fileStem;   // "<base>_<variant>" e.g. "芳乃a_0"
    std::string groupName;  // group the layer belongs to ("" = standalone)
    std::string layerName;  // display name inside the group
    int left = 0, top = 0;
    int width = 0, height = 0;
    std::string archivePath; // full path inside the XP3, e.g.
                            // "fgimage\\１芳乃\\芳乃a_0_1862.tlg"
};

// Everything needed to composite one character sprite.
struct SpriteSheet {
    bool ok = false;
    std::string error;
    int canvasWidth = 0;
    int canvasHeight = 0;
    int xOffset = 0;
    int yOffset = 0;
    // Base artwork variants from the .stand file, keyed by dress name.
    std::map<std::string, std::string> dressBase;   // dress -> "芳乃a"
    std::vector<std::string> levelOffsets;           // raw leveloffset pairs
    // The layer table, keyed by layer_id.
    std::map<int, SpriteLayer> layers;
    // The index rows.
    std::vector<SpriteIndexRow> index;
    // Where the layer images live: "fgimage\\１芳乃" and "芳乃a_0".
    std::string dirPath;
    std::string fileStem;

    // Select the layers for a (dress, face) pair. `face` may carry a
    // suffix: "h" adds the cheek layer, "n" selects a tear layer.
    bool select(const std::string& dress, const std::string& face,
                std::vector<SpritePiece>& out, std::string* err) const;
};

// Parse a layer table (.txt). `text` is the decoded UTF-8 content.
bool parseSpriteLayerTable(const std::string& text, SpriteSheet& sheet, std::string* err);

// Parse an index file (_info.txt).
bool parseSpriteIndex(const std::string& text, SpriteSheet& sheet, std::string* err);

// Parse a .stand file. It is a TJS array literal; only the fields we need
// are extracted (filename / xoffset / yoffset / leveloffset).
bool parseSpriteStand(const std::string& text, SpriteSheet& sheet, std::string* err);

// Build the archive-relative file name for a layer image.
// The .txt file lives in fgimage\<dir>\<base>_<n>.txt and the images in the
// same directory as "<base>_<n>_<layerId>.tlg".
std::string spriteLayerFileName(const std::string& fileStem, int layerId);

// Decode a table file to UTF-8. Kirikiri writes these tables as UTF-16LE
// with a BOM (0xFF 0xFE); a few games use UTF-8 or Shift-JIS instead.
// Returns false when the bytes cannot be decoded.
bool decodeSpriteText(const std::vector<uint8_t>& bytes, std::string& out, std::string* err);

}  // namespace galbox
