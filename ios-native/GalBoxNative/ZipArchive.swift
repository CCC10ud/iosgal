import Foundation
import Compression
import CoreFoundation

/// Minimal read-only zip extractor built on Apple's Compression framework.
/// Games are shipped as .zip far more often than as a bare .xp3, and iOS has
/// no API that opens an archive — so the app used to tell the player to unzip
/// on a desktop first. Only what a game archive actually uses is supported: stored
/// and deflated entries, no encryption, no Zip64.
enum ZipError: LocalizedError {
    case notZip
    case zip64
    case encrypted(String)
    case unsupportedMethod(Int, String)
    case corrupt(String)
    case badPath(String)

    var errorDescription: String? {
        switch self {
        case .notZip: return "不是有效的 zip 压缩包（找不到中央目录）"
        case .zip64: return "这个 zip 用了 Zip64 扩展，当前不支持；请改用 .xp3 或解压后导入"
        case .encrypted(let name): return "压缩包已加密，无法解压：\(name)"
        case .unsupportedMethod(let m, let name): return "不支持的压缩方式 \(m)：\(name)"
        case .corrupt(let name): return "压缩数据损坏：\(name)"
        case .badPath(let name): return "压缩包内含不安全路径：\(name)"
        }
    }
}

struct ZipEntry {
    let name: String
    let method: UInt16
    let flags: UInt16
    let compressedSize: Int
    let uncompressedSize: Int
    let localHeaderOffset: Int
}

enum ZipArchive {

    static let utf8Flag: UInt16 = 0x0800

    /// Reads the central directory without touching the payload. Cheap enough
    /// to run before deciding where to extract.
    static func entries(at url: URL) throws -> [ZipEntry] {
        let data = try Data(contentsOf: url, options: .mappedIfSafe)
        return try data.withUnsafeBytes { raw -> [ZipEntry] in
            guard let base = raw.baseAddress else { throw ZipError.notZip }
            let eocd = try findCentralDirectory(base: base, count: raw.count)
            let count = Int(u16(base, eocd + 10))
            let start = Int(u32(base, eocd + 16))
            if count == 0xFFFF || start == 0xFFFF_FFFF { throw ZipError.zip64 }
            return try parseEntries(base: base, total: raw.count, offset: start, count: count)
        }
    }

    /// Extracts every file entry under `directory`, in archive order.
    /// Returns the number of files written.
    @discardableResult
    static func extract(_ url: URL, to directory: URL,
                        progress: ((Int, Int, String) -> Void)? = nil) throws -> Int {
        let data = try Data(contentsOf: url, options: .mappedIfSafe)
        return try data.withUnsafeBytes { raw -> Int in
            guard let base = raw.baseAddress else { throw ZipError.notZip }
            let eocd = try findCentralDirectory(base: base, count: raw.count)
            let count = Int(u16(base, eocd + 10))
            let cdOffset = Int(u32(base, eocd + 16))
            if count == 0xFFFF || cdOffset == 0xFFFF_FFFF { throw ZipError.zip64 }
            let list = try parseEntries(base: base, total: raw.count, offset: cdOffset, count: count)

            let fm = FileManager.default
            try fm.createDirectory(at: directory, withIntermediateDirectories: true)
            var written = 0

            for (index, entry) in list.enumerated() {
                progress?(index + 1, list.count, entry.name)
                let trimmed = entry.name.hasSuffix("/") ? String(entry.name.dropLast()) : entry.name
                if trimmed.isEmpty || trimmed.hasPrefix("__MACOSX") { continue }
                if entry.name.hasSuffix("/") { continue }
                let full = try safeURL(for: entry.name, under: directory)
                if entry.flags & 0x1 != 0 { throw ZipError.encrypted(entry.name) }

                // Local header repeats the name/extra lengths, and they are usually
                // different from the central directory's — that is where a naive
                // reader starts inside the wrong bytes.
                let lho = entry.localHeaderOffset
                guard lho + 30 <= raw.count, u32(base, lho) == 0x0403_4b50 else {
                    throw ZipError.corrupt(entry.name)
                }
                let nameLen = Int(u16(base, lho + 26))
                let extraLen = Int(u16(base, lho + 28))
                let dataStart = lho + 30 + nameLen + extraLen
                guard dataStart + entry.compressedSize <= raw.count else {
                    throw ZipError.corrupt(entry.name)
                }

                let payload: Data
                switch entry.method {
                case 0:
                    payload = Data(bytes: base.advanced(by: dataStart), count: entry.compressedSize)
                case 8:
                    payload = try inflate(base: base.advanced(by: dataStart),
                                          size: entry.compressedSize,
                                          expected: entry.uncompressedSize,
                                          name: entry.name)
                default:
                    throw ZipError.unsupportedMethod(Int(entry.method), entry.name)
                }

                try fm.createDirectory(at: full.deletingLastPathComponent(),
                                       withIntermediateDirectories: true)
                try payload.write(to: full, options: .atomic)
                written += 1
            }
            return written
        }
    }

    // MARK: - internals

    private static func findCentralDirectory(base: UnsafeRawPointer, count: Int) throws -> Int {
        // The end-of-central-directory record sits within the last 64 KB + 22
        // bytes (a comment can push it back but never further than that).
        let window = min(count, 65_557)
        var off = count - 22
        let floor = count - window
        while off >= floor {
            if u32(base, off) == 0x0605_4b50 { return off }
            off -= 1
        }
        throw ZipError.notZip
    }

    private static func parseEntries(base: UnsafeRawPointer, total: Int,
                                     offset: Int, count: Int) throws -> [ZipEntry] {
        var out: [ZipEntry] = []
        out.reserveCapacity(count)
        var p = offset
        for _ in 0..<count {
            guard p + 46 <= total, u32(base, p) == 0x0201_4b50 else {
                throw ZipError.corrupt("第 \(out.count + 1) 个目录项")
            }
            let flags = u16(base, p + 8)
            let method = u16(base, p + 10)
            let compSize = Int(u32(base, p + 20))
            let uncompSize = Int(u32(base, p + 24))
            let nameLen = Int(u16(base, p + 28))
            let extraLen = Int(u16(base, p + 30))
            let commentLen = Int(u16(base, p + 32))
            let lho = Int(u32(base, p + 42))
            if compSize == 0xFFFF_FFFF || uncompSize == 0xFFFF_FFFF || lho == 0xFFFF_FFFF {
                throw ZipError.zip64
            }
            let nameData = Data(bytes: base.advanced(by: p + 46), count: nameLen)
            let name = decodeName(nameData, utf8: flags & utf8Flag != 0)
            out.append(ZipEntry(name: name, method: method, flags: flags,
                                compressedSize: compSize, uncompressedSize: uncompSize,
                                localHeaderOffset: lho))
            p += 46 + nameLen + extraLen + commentLen
        }
        return out
    }

    private static func decodeName(_ data: Data, utf8: Bool) -> String {
        if utf8, let s = String(data: data, encoding: .utf8) { return s }
        if let s = String(data: data, encoding: .utf8) { return s }
        // Windows-made archives often store GBK names without the UTF-8 flag.
        let gb = CFStringConvertEncodingToNSStringEncoding(
            CFStringEncoding(CFStringEncodings.GB_18030_2000.rawValue))
        if let s = String(data: data, encoding: String.Encoding(rawValue: gb)) { return s }
        if let s = String(data: data, encoding: .isoLatin1) { return s }
        return "未命名条目"
    }

    private static func safeURL(for name: String, under root: URL) throws -> URL {
        // Reject absolute paths and any ".." segment before a single byte is
        // written; zip entries are attacker-controlled strings.
        let parts = name.replacingOccurrences(of: "\\", with: "/")
            .split(separator: "/", omittingEmptySubsequences: true)
        if name.hasPrefix("/") || parts.contains("..") { throw ZipError.badPath(name) }
        var url = root
        for part in parts {
            if part == "." { continue }
            url.appendPathComponent(String(part))
        }
        guard url.path.hasPrefix(root.path) else { throw ZipError.badPath(name) }
        return url
    }

    private static func inflate(base: UnsafeRawPointer, size: Int, expected: Int,
                                name: String) throws -> Data {
        guard expected > 0 else { return Data() }
        let src = base.assumingMemoryBound(to: UInt8.self)
        var dst = [UInt8](repeating: 0, count: expected)
        let produced: Int = dst.withUnsafeMutableBytes { d -> Int in
            guard let dp = d.bindMemory(to: UInt8.self).baseAddress else { return 0 }
            return compression_decode_buffer(dp, expected, src, size, nil, COMPRESSION_ZLIB)
        }
        guard produced == expected else { throw ZipError.corrupt(name) }
        return Data(dst)
    }

    // Byte-at-a-time so unaligned offsets never trap; these records are tiny
    // compared with the payload next to them.
    private static func u16(_ base: UnsafeRawPointer, _ off: Int) -> UInt16 {
        UInt16(base.load(fromByteOffset: off, as: UInt8.self)) |
        (UInt16(base.load(fromByteOffset: off + 1, as: UInt8.self)) << 8)
    }

    private static func u32(_ base: UnsafeRawPointer, _ off: Int) -> UInt32 {
        UInt32(u16(base, off)) | (UInt32(u16(base, off + 2)) << 16)
    }
}
