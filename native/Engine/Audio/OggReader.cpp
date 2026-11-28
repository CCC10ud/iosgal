#include "OggReader.hpp"

#include <cstring>

namespace galbox {

bool OggReader::parse(const uint8_t* bytes, size_t size, std::string* err) {
    packets_.clear();
    copies_.clear();
    serial_ = -1;
    lastGranule_ = -1;
    pageCount_ = 0;
    opusHead_ = OpusHead{};
    vorbisId_ = VorbisId{};

    if (!bytes || size < 27) {
        if (err) *err = "Ogg 数据太短，连一页页头都不够";
        return false;
    }
    size_t pos = 0;
    // Packet bytes accumulated across page boundaries. `accumulating` is true
    // while a packet started with a 255 lacing value and is still open.
    std::vector<uint8_t> pending;
    bool accumulating = false;

    while (pos + 27 <= size) {
        const uint8_t* page = bytes + pos;
        if (std::memcmp(page, "OggS", 4) != 0) {
            if (err) *err = "在第 " + std::to_string(pos) + " 字节处不是 OggS 页头";
            return false;
        }
        const uint8_t version = page[4];
        if (version != 0) {
            if (err) *err = "不支持的 Ogg 版本 " + std::to_string(version);
            return false;
        }
        const uint8_t headerType = page[5];
        const int64_t granule = (int64_t)le64(page + 6);
        const int32_t serial = (int32_t)le32(page + 14);
        const uint8_t segments = page[26];
        if (pos + 27u + segments > size) {
            if (err) *err = "Ogg 页面段表被截断";
            return false;
        }
        const uint8_t* table = page + 27;
        size_t dataOff = pos + 27 + segments;
        size_t dataLen = 0;
        for (uint8_t i = 0; i < segments; ++i) dataLen += table[i];
        if (dataOff + dataLen > size) {
            if (err) *err = "Ogg 页面数据被截断";
            return false;
        }

        // Chained / multiplexed files: keep only the first logical stream.
        if (serial_ < 0) {
            if (!(headerType & 0x02)) {   // must start with a BOS page
                if (err) *err = "首个 Ogg 页面不是 BOS，无法确定逻辑流";
                return false;
            }
            serial_ = serial;
        }
        if (serial != serial_) {
            pos = dataOff + dataLen;
            continue;
        }

        ++pageCount_;
        lastGranule_ = granule;
        const bool eosPage = (headerType & 0x04) != 0;

        // A page that is not marked "continued" starts a fresh packet.
        if (!(headerType & 0x01)) {
            pending.clear();
            accumulating = false;
        }

        size_t cur = dataOff;
        size_t runStart = cur;             // first byte of the current packet here
        bool crossPage = accumulating;     // packet began on an earlier page
        for (uint8_t i = 0; i < segments; ++i) {
            const size_t lac = table[i];
            const bool lastSegment = (i + 1 == segments);
            if (crossPage) pending.insert(pending.end(), bytes + cur, bytes + cur + lac);
            if (lac == 255) {
                // Packet continues into the next segment / page.
                accumulating = true;
                cur += 255;
                continue;
            }
            OggPacket pkt;
            if (crossPage) {
                copies_.emplace_back(std::move(pending));
                pending.clear();
                pkt.data = copies_.back().data();
                pkt.size = copies_.back().size();
                crossPage = false;
            } else {
                // Same page: Ogg stores a packet's segments back to back, so
                // the bytes are already contiguous and no copy is needed.
                pkt.data = bytes + runStart;
                pkt.size = (cur + lac) - runStart;
            }
            pkt.granule = granule;
            pkt.bos = (headerType & 0x02) && i == 0;
            pkt.eos = eosPage && lastSegment;
            packets_.push_back(pkt);
            cur += lac;
            runStart = cur;
            accumulating = false;
        }

        pos = dataOff + dataLen;
    }

    if (packets_.empty()) {
        if (err) *err = "Ogg 里没有任何音频包";
        return false;
    }

    // Codec headers.
    const OggPacket& first = packets_[0];
    if (first.size >= 19 && std::memcmp(first.data, "OpusHead", 8) == 0) {
        opusHead_.valid = true;
        opusHead_.version = first.data[8];
        opusHead_.channels = first.data[9];
        opusHead_.preSkip = le16(first.data + 10);
        opusHead_.inputRate = le32(first.data + 12);
        opusHead_.outputGain = (int16_t)le16(first.data + 16);
        opusHead_.mappingFamily = first.data[18];
    } else if (first.size >= 30 && first.data[0] == 0x01 &&
               std::memcmp(first.data + 1, "vorbis", 6) == 0) {
        vorbisId_.valid = true;
        vorbisId_.channels = first.data[11];
        vorbisId_.sampleRate = le32(first.data + 12);
        vorbisId_.nominalBitrate = (int32_t)le32(first.data + 20);
    } else {
        if (err) *err = "Ogg 首包既不是 OpusHead 也不是 Vorbis 标识头";
        return false;
    }
    return true;
}

}  // namespace galbox
