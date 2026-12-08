// GalBox Native Engine - XP3 archive reader
// Byte layout follows Kirikiri2 / Kirikiroid2 src/core/base/XP3Archive.cpp:
//   header  11 bytes  "XP3\r\n \n\x1a\x8b\x67\x01"
//   +11     uint64 LE index offset (relative to archive base)
//   index   1 byte flag (0x07 encode mask: 0 raw / 1 zlib, 0x80 continue)
//   chunks  4-byte ASCII name + uint64 LE size + payload ("File"/"info"/"segm"/"adlr")
#pragma once
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace galbox {

// Extraction filter hook, mirrors Kirikiri2's
// Storages.setXP3ArchiveExtractionFilter(callback). Called on each stored
// segment immediately after reading it from disk and BEFORE zlib inflation:
//   hash         : 'adlr' value of the containing file
//   logicalOffset: offset of this segment inside the in-archive file
//   buf, len     : raw stored bytes, may be modified in place
// Games that need per-title decryption (e.g. YuzuSoft cxdec) register a
// callback here; data.xp3 of Senren*Banka needs none (plain zlib segments).
using XP3ExtractionFilter = std::function<void(uint32_t hash, uint64_t logicalOffset,
                                               uint8_t* buf, size_t len)>;

struct XP3Segment {
    bool compressed = false;
    uint64_t start = 0;       // absolute offset in the .xp3 file
    uint64_t logical = 0;     // offset inside the in-archive file
    uint64_t orgSize = 0;     // uncompressed size
    uint64_t arcSize = 0;     // stored size
};

struct XP3Entry {
    std::string name;         // UTF-8
    std::string lowerName;    // case-folded ASCII for lookup
    uint32_t hash = 0;        // 'adlr' chunk value
    uint64_t orgSize = 0;
    uint64_t arcSize = 0;
    bool protectedFlag = false;
    std::vector<XP3Segment> segments;
};

class XP3Archive {
public:
    static const uint8_t kMark[11];
    static const size_t kMaxIndexSize = 64u * 1024u * 1024u;
    static const int kMaxIndexChain = 16;

    ~XP3Archive();
    bool open(const std::string& path, std::string* err);
    void close();
    bool isOpen() const { return opened_; }
    // True when `open` was given a folder and the archive is backed by loose
    // files on disk (Kirikiri unpacked "Data folder" form) rather than a .xp3.
    bool isDirectoryMode() const { return dirMode_; }

    size_t count() const { return entries_.size(); }
    const std::vector<XP3Entry>& entries() const { return entries_; }
    const XP3Entry* find(const std::string& name) const;
    bool read(const std::string& name, std::vector<uint8_t>& out, std::string* err);
    bool readAsText(const std::string& name, std::string& out, std::string* err);

    // Resolve a bare resource name to the real in-archive path.
    //
    // Compiled scenarios (SCN) reference art by its bare stem only, e.g.
    // "空_青空" or "bgm10", while the archive stores "bgimage\空_青空.png"
    // and "bgm\BGM10.opus". The lookup is case-insensitive and tries, in
    // order: an exact path match, then the same stem under each resource
    // directory (kResourceDirPriority), then any unique stem match.
    // Returns an empty string when nothing matches.
    std::string resolveResource(const std::string& bareName) const;

    // Directory priority used by resolveResource (backgrounds first).
    static const std::vector<std::string>& resourceDirPriority();

    // --- patch.xp3 覆盖层（Kirikiri 的标准补丁机制） ---------------------
    // 资源站流通的包里，data.xp3 之外常有 patch.xp3 / patch2.xp3 … ：
    // **同名文件以后面的为准**。千恋的 patch.xp3（164 MB / 50 条）里就全是
    // `ev*.pimg`（事件 CG），不接这层的话事件场景直接没图。
    // 顺序：patch2 > patch > data；查不到再落回主包。
    int overlayCount() const { return (int)overlays_.size(); }
    const XP3Archive* overlayAt(int i) const;
    const std::string& overlayPathAt(int i) const;

    const std::string& path() const { return path_; }
    uint64_t baseOffset() const { return base_; }
    const std::vector<std::string>& warnings() const { return warnings_; }

    // Per-title extraction filter (see XP3ExtractionFilter). Empty by default
    // => standard archives such as Senren*Banka data.xp3 decode with plain zlib.
    void setExtractionFilter(XP3ExtractionFilter fn) { filter_ = std::move(fn); }
    bool hasExtractionFilter() const { return static_cast<bool>(filter_); }

private:
    bool readAt(uint64_t off, uint8_t* dst, size_t len);
    bool locateBase(std::string* err);
    bool loadIndexChain(std::string* err);
    bool parseIndex(const std::vector<uint8_t>& idx, std::string* err);
    bool fail(std::string* err, const std::string& msg);

    // Directory ("Data folder") support, mirroring Kirikiri's acceptance of a
    // folder as the game root. When a folder is opened we either delegate to the
    // embedded data.xp3 (preferred) or build a virtual archive from loose files.
    bool openDir(const std::string& dir, std::string* err);
    void collectDir(const std::string& dir, const std::string& rel, int depth);

    std::ifstream file_;
    std::string path_;
    uint64_t fileSize_ = 0;
    uint64_t base_ = 0;
    bool opened_ = false;
    std::vector<XP3Entry> entries_;
    std::vector<std::string> warnings_;
    XP3ExtractionFilter filter_;

    bool dirMode_ = false;
    std::string dirRoot_;
    std::map<std::string, std::string> dirFiles_;   // lowerName -> absolute path
    std::map<std::string, std::string> dirBase_;     // lower basename -> absolute path

    // Resource stem index: lowercased stem (file name without extension) ->
    // archive path. Used by resolveResource() to map a bare SCN reference
    // such as "空_青空" onto "bgimage\空_青空.png".
    std::map<std::string, std::string> stemIndex_;
    // "lowercased dir/stem" -> archive path, for directory-priority lookups.
    std::map<std::string, std::string> dirStemIndex_;
    void buildResourceIndex();

    // 打开 dir 里的 patch*.xp3（按序号从小到大追加，查询时倒序命中）。
    // isOverlay_ 的子档案不会再递归找 patch，避免自引。
    bool openPatchOverlays(const std::string& dir);
    bool isOverlay_ = false;
    std::vector<std::shared_ptr<XP3Archive>> overlays_;
};

}  // namespace galbox
