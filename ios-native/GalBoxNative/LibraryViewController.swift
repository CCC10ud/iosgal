import UIKit
import UniformTypeIdentifiers

private struct PackageItem {
    enum Source {
        case path(String)          // Documents 里的拷贝，或随包内置的演示
        case bookmark(String)      // 「文件」App 里原地读取，id 指向 PackageBookmarks
    }
    let title: String
    let source: Source
    let engine: String
    let detail: String
}

// MARK: - 原地读取的书签库

/// 选中的游戏可以**不拷贝**：把 security-scoped bookmark 存下来，每次玩的时候
/// 重新解析 + startAccessing，内核直接 fopen 那个路径。省掉 4 GB 的二次占用，
/// 也省掉「拷到一半」这档事。
struct LinkedPackage: Codable {
    var id: String
    var name: String
    var bookmark: Data
    var engine: String
    var isFolder: Bool
    var addedAt: Date
}

final class PackageBookmarks {

    static let shared = PackageBookmarks()

    private var loaded = false
    private var list: [LinkedPackage] = []

    private var fileURL: URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("linked-packages.json")
    }

    private func loadIfNeeded() {
        guard !loaded else { return }
        loaded = true
        guard let data = try? Data(contentsOf: fileURL),
              let decoded = try? JSONDecoder().decode([LinkedPackage].self, from: data) else { return }
        list = decoded
    }

    var all: [LinkedPackage] {
        loadIfNeeded()
        return list
    }

    func add(_ p: LinkedPackage) {
        loadIfNeeded()
        list.removeAll { $0.name == p.name }
        list.append(p)
        save()
    }

    func remove(id: String) {
        loadIfNeeded()
        list.removeAll { $0.id == id }
        save()
    }

    func replaceBookmark(id: String, data: Data) {
        loadIfNeeded()
        if let i = list.firstIndex(where: { $0.id == id }) { list[i].bookmark = data; save() }
    }

    private func save() {
        guard let data = try? JSONEncoder().encode(list) else { return }
        try? data.write(to: fileURL, options: .atomic)
    }

    /// 解析失败（文件被挪走/权限失效）返回 nil，UI 提示重新添加。
    /// 建书签也可能因为 provider 无响应而长时间阻塞，包一层超时。
    func makeBookmark(_ url: URL, timeout: Double = 8) -> Data? {
        let sem = DispatchSemaphore(value: 0)
        var data: Data?
        DispatchQueue.global(qos: .userInitiated).async {
            defer { sem.signal() }
            data = try? url.bookmarkData(options: [],
                                         includingResourceValuesForKeys: nil,
                                         relativeTo: nil)
        }
        if sem.wait(timeout: .now() + timeout) == .timedOut { return nil }
        return data
    }

    func resolve(_ p: LinkedPackage) -> URL? {
        var stale = false
        guard let url = try? URL(resolvingBookmarkData: p.bookmark,
                                 options: [.withoutUI], relativeTo: nil,
                                 bookmarkDataIsStale: &stale) else { return nil }
        if stale, let fresh = try? url.bookmarkData(options: [],
                                                   includingResourceValuesForKeys: nil,
                                                   relativeTo: nil) {
            replaceBookmark(id: p.id, data: fresh)
        }
        return url
    }
}

/// 给可能被 provider（网盘/云端）卡住的调用套一个硬超时。
enum Timed {
    static func run<T>(_ seconds: Double, _ body: @escaping () -> T?) -> T? {
        let sem = DispatchSemaphore(value: 0)
        var value: T?
        DispatchQueue.global(qos: .userInitiated).async {
            defer { sem.signal() }
            value = body()
        }
        if sem.wait(timeout: .now() + seconds) == .timedOut { return nil }
        return value
    }
}

/// 判断一个选中的位置能不能「原地读」。能读就不用拷。
enum PackageProbe {

    /// XP3 的起始标记（和内核 kMark 完全一致）。
    static let xp3Mark = Data([0x58, 0x50, 0x33, 0x0d, 0x0a, 0x20,
                               0x0a, 0x1a, 0x8b, 0x67, 0x01])

    /// 读 11 字节头。**必须带超时**：文件在网盘/云端是占位文件时，provider 不回话
    /// 之前 open()/read() 会一直阻塞（不报错、不返回），探针线程就此卡死，UI 看起来
    /// 就是「一直转圈」。超时即判定「原地读不了」，交给拷贝兜底。
    static func isReadableXP3(_ url: URL, timeout: Double = 6) -> Bool {
        let sem = DispatchSemaphore(value: 0)
        var ok = false
        DispatchQueue.global(qos: .userInitiated).async {
            defer { sem.signal() }
            guard let h = try? FileHandle(forReadingFrom: url) else { return }
            defer { try? h.close() }
            guard let head = try? h.read(upToCount: 11), head.count == 11 else { return }
            ok = (head == xp3Mark)
        }
        if sem.wait(timeout: .now() + timeout) == .timedOut { return false }
        return ok
    }

    static func findXP3(in dir: URL, depth: Int = 3) -> URL? {
        let fm = FileManager.default
        var preferred: URL?
        var fallback: URL?
        var level = [dir]
        for _ in 0..<depth {
            var next: [URL] = []
            for d in level {
                guard let names = try? fm.contentsOfDirectory(atPath: d.path) else { continue }
                for n in names.sorted() {
                    let u = d.appendingPathComponent(n)
                    if n.lowercased().hasSuffix(".xp3") {
                        if n.lowercased() == "data.xp3" { preferred = u }
                        else if fallback == nil { fallback = u }
                    } else if !n.hasPrefix("."),
                              (try? u.resourceValues(forKeys: [.isDirectoryKey]))?.isDirectory == true {
                        next.append(u)
                    }
                }
            }
            level = next
        }
        return preferred ?? fallback
    }

    /// 返回可以直接交给内核的路径（.xp3 文件或游戏文件夹）；读不出来返回 nil。
    static func playableRoot(_ url: URL, isFolder: Bool) -> URL? {
        if !isFolder {
            return isReadableXP3(url) ? url : nil
        }
        if let xp3 = findXP3(in: url), isReadableXP3(xp3) { return url }
        let names = (try? FileManager.default.contentsOfDirectory(atPath: url.path)) ?? []
        if names.contains(where: { $0.hasSuffix(".ks") || $0.hasSuffix(".tjs") || $0.hasSuffix(".scn") }) {
            return url
        }
        return nil
    }
}

/// 取消令牌：导入跑在后台线程，UI 线程只翻一个受锁保护的布尔值。
final class ImportCancelToken {
    private let lock = NSLock()
    private var cancelled = false

    func cancel() {
        lock.lock(); cancelled = true; lock.unlock()
    }

    var isCancelled: Bool {
        lock.lock(); defer { lock.unlock() }
        return cancelled
    }
}

enum ImportError: LocalizedError {
    case cancelled
    var errorDescription: String? { "已取消" }
}

/// 导入进度卡：标题 + 进度条 + 百分比 + 明细（字节/速度/剩余时间）+ 取消。
/// 大包（2.3 GB）导入要几分钟，只转圈会让用户以为卡死。
final class ImportHUD: UIView {

    var onCancel: (() -> Void)?

    private let card = UIView()
    private let captionLabel = UILabel()
    private let bar = UIProgressView(progressViewStyle: .default)
    private let percentLabel = UILabel()
    private let detailLabel = UILabel()
    private let cancelButton = UIButton(type: .system)

    init() {
        super.init(frame: .zero)
        translatesAutoresizingMaskIntoConstraints = false
        backgroundColor = UIColor.black.withAlphaComponent(0.62)

        card.translatesAutoresizingMaskIntoConstraints = false
        card.backgroundColor = UIColor(red: 0.11, green: 0.13, blue: 0.19, alpha: 0.98)
        card.layer.cornerRadius = 16
        addSubview(card)

        captionLabel.textColor = .white
        captionLabel.font = .systemFont(ofSize: 15, weight: .semibold)
        captionLabel.numberOfLines = 2

        percentLabel.textColor = UIColor(red: 0.45, green: 0.74, blue: 1.0, alpha: 1)
        percentLabel.font = .monospacedDigitSystemFont(ofSize: 15, weight: .semibold)

        bar.progressTintColor = UIColor(red: 0.45, green: 0.74, blue: 1.0, alpha: 1)
        bar.trackTintColor = UIColor.white.withAlphaComponent(0.16)

        detailLabel.textColor = UIColor.white.withAlphaComponent(0.7)
        detailLabel.font = .systemFont(ofSize: 12)
        detailLabel.numberOfLines = 3

        cancelButton.setTitle("取消导入", for: .normal)
        cancelButton.setTitleColor(UIColor(red: 1.0, green: 0.55, blue: 0.45, alpha: 1), for: .normal)
        cancelButton.titleLabel?.font = .systemFont(ofSize: 14)
        cancelButton.addTarget(self, action: #selector(tapCancel), for: .touchUpInside)

        for v in [captionLabel, percentLabel, bar, detailLabel, cancelButton] {
            v.translatesAutoresizingMaskIntoConstraints = false
            card.addSubview(v)
        }

        let preferredWidth = card.widthAnchor.constraint(equalToConstant: 330)
        preferredWidth.priority = .defaultHigh
        preferredWidth.isActive = true

        NSLayoutConstraint.activate([
            card.centerYAnchor.constraint(equalTo: centerYAnchor),
            card.centerXAnchor.constraint(equalTo: centerXAnchor),
            card.leadingAnchor.constraint(greaterThanOrEqualTo: leadingAnchor, constant: 24),
            card.trailingAnchor.constraint(lessThanOrEqualTo: trailingAnchor, constant: -24),

            captionLabel.topAnchor.constraint(equalTo: card.topAnchor, constant: 18),
            captionLabel.leadingAnchor.constraint(equalTo: card.leadingAnchor, constant: 18),
            captionLabel.trailingAnchor.constraint(equalTo: percentLabel.leadingAnchor, constant: -8),

            percentLabel.centerYAnchor.constraint(equalTo: captionLabel.centerYAnchor),
            percentLabel.trailingAnchor.constraint(equalTo: card.trailingAnchor, constant: -18),

            bar.topAnchor.constraint(equalTo: captionLabel.bottomAnchor, constant: 12),
            bar.leadingAnchor.constraint(equalTo: card.leadingAnchor, constant: 18),
            bar.trailingAnchor.constraint(equalTo: card.trailingAnchor, constant: -18),

            detailLabel.topAnchor.constraint(equalTo: bar.bottomAnchor, constant: 10),
            detailLabel.leadingAnchor.constraint(equalTo: card.leadingAnchor, constant: 18),
            detailLabel.trailingAnchor.constraint(equalTo: card.trailingAnchor, constant: -18),

            cancelButton.topAnchor.constraint(equalTo: detailLabel.bottomAnchor, constant: 12),
            cancelButton.trailingAnchor.constraint(equalTo: card.trailingAnchor, constant: -12),
            cancelButton.bottomAnchor.constraint(equalTo: card.bottomAnchor, constant: -10)
        ])
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    @objc private func tapCancel() {
        cancelButton.isEnabled = false
        cancelButton.setTitle("正在取消…", for: .normal)
        onCancel?()
    }

    func update(fraction: Double, caption: String, detail: String) {
        let f = Float(max(0, min(1, fraction)))
        bar.setProgress(f, animated: true)
        percentLabel.text = String(format: "%.0f%%", f * 100)
        if captionLabel.text != caption { captionLabel.text = caption }
        if detailLabel.text != detail { detailLabel.text = detail }
    }
}

/// 文件/文件夹导入的底层动作：先算总量，再按 1 MB 分块拷，块级回调给 UI。
enum FileImport {

    static let chunkSize = 1 << 20

    struct Plan {
        var bytes: Int64 = 0
        var files: Int = 0
    }

    /// 统计总量。文件夹逐文件累加；符号链接跳过（避免自指循环）。
    static func plan(for url: URL, isDirectory: Bool) -> Plan {
        var p = Plan()
        let fm = FileManager.default
        guard isDirectory else {
            let size = (try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0
            p.bytes = Int64(size)
            p.files = 1
            return p
        }
        let en = fm.enumerator(at: url,
                               includingPropertiesForKeys: [.fileSizeKey, .isRegularFileKey,
                                                            .isSymbolicLinkKey],
                               options: [.skipsHiddenFiles])
        while let f = en?.nextObject() as? URL {
            guard let v = try? f.resourceValues(forKeys: [.fileSizeKey, .isRegularFileKey,
                                                          .isSymbolicLinkKey]) else { continue }
            if v.isSymbolicLink == true { continue }
            if v.isRegularFile == true {
                p.bytes += Int64(v.fileSize ?? 0)
                p.files += 1
            }
        }
        return p
    }

    /// 整个文件夹逐文件拷贝，保留子目录结构。目标里已存在且大小一致的直接跳过 →
    /// 上次被系统挂起/手动取消，再导同一个会接着拷而不是从头来。
    @discardableResult
    static func copyTree(_ src: URL, toDir dst: URL, token: ImportCancelToken,
                         onBytes: @escaping (Int64, String) -> Void) throws -> Int {
        let fm = FileManager.default
        try fm.createDirectory(at: dst, withIntermediateDirectories: true)
        var written = 0
        let en = fm.enumerator(at: src,
                               includingPropertiesForKeys: [.isRegularFileKey, .isSymbolicLinkKey],
                               options: [.skipsHiddenFiles])
        while let f = en?.nextObject() as? URL {
            if token.isCancelled { throw ImportError.cancelled }
            guard let v = try? f.resourceValues(forKeys: [.isRegularFileKey,
                                                          .isSymbolicLinkKey]) else { continue }
            if v.isSymbolicLink == true { continue }
            guard v.isRegularFile == true else { continue }
            let relative = f.path.hasPrefix(src.path)
                ? String(f.path.dropFirst(src.path.count))
                : "/" + f.lastPathComponent
            let out = dst.appendingPathComponent(relative.hasPrefix("/")
                                                 ? String(relative.dropFirst())
                                                 : relative)
            try fm.createDirectory(at: out.deletingLastPathComponent(),
                                   withIntermediateDirectories: true)
            try copyFile(f, to: out, token: token, onBytes: onBytes)
            written += 1
        }
        return written
    }

    /// 分块拷贝单个文件：copyItem 不给进度，这里自己读自己写。
    static func copyFile(_ src: URL, to dst: URL, token: ImportCancelToken,
                         onBytes: @escaping (Int64, String) -> Void) throws {
        let fm = FileManager.default
        let srcSize = Int64((try? src.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0)
        // 断点续拷：目标已有且大小一致，视作已拷完。
        let dstSize = Int64((try? dst.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? -1)
        if srcSize > 0 && dstSize == srcSize {
            onBytes(dstSize, src.lastPathComponent)
            return
        }
        var attempt = 0
        while true {
            attempt += 1
            do {
                try? fm.removeItem(at: dst)
                guard fm.createFile(atPath: dst.path, contents: nil) else {
                    throw NSError(domain: "GalBoxImport", code: 1, userInfo: [
                        NSLocalizedDescriptionKey: "无法创建 \(dst.lastPathComponent)"])
                }
                let inH = try FileHandle(forReadingFrom: src)
                defer { try? inH.close() }
                let outH = try FileHandle(forWritingTo: dst)
                defer { try? outH.close() }
                var produced: Int64 = 0
                while true {
                    if token.isCancelled { throw ImportError.cancelled }
                    let data = try inH.read(upToCount: chunkSize) ?? Data()
                    if data.isEmpty { break }
                    try outH.write(contentsOf: data)
                    produced += Int64(data.count)
                    onBytes(produced, src.lastPathComponent)
                }
                return
            } catch ImportError.cancelled {
                throw ImportError.cancelled
            } catch {
                // iCloud / 「文件」App 里的占位文件：先请求下载，再重试。
                let ubiquitous = (try? src.resourceValues(forKeys: [.isUbiquitousItemKey]))?
                    .isUbiquitousItem ?? false
                guard ubiquitous, attempt <= 3 else { throw error }
                try? fm.startDownloadingUbiquitousItem(at: src)
                for _ in 0..<30 {
                    if token.isCancelled { throw ImportError.cancelled }
                    let status = (try? src.resourceValues(
                        forKeys: [.ubiquitousItemDownloadingStatusKey]))?
                        .ubiquitousItemDownloadingStatus
                    if status == .current { break }
                    Thread.sleep(forTimeInterval: 1)
                }
            }
        }
    }

    static func humanBytes(_ bytes: Int64) -> String {
        let units = ["B", "KB", "MB", "GB", "TB"]
        var value = Double(bytes)
        var unit = 0
        while value >= 1024 && unit < units.count - 1 { value /= 1024; unit += 1 }
        return unit <= 1
            ? String(format: "%.0f %@", value, units[unit])
            : String(format: "%.2f %@", value, units[unit])
    }

    static func humanDuration(_ seconds: Double) -> String {
        guard seconds.isFinite, seconds > 0 else { return "—" }
        if seconds < 60 { return String(format: "%.0f 秒", seconds) }
        let m = Int(seconds / 60), s = Int(seconds.truncatingRemainder(dividingBy: 60))
        if m < 60 { return "\(m) 分 \(s) 秒" }
        return "\(m / 60) 小时 \(m % 60) 分"
    }
}

/// 只读诊断面板：构建标记 / Documents / 书签 / 导入日志末几行。真机上没法连
/// 调试器时，这是唯一能看清「到底走到哪一步」的通道（左上角「诊断」）。
final class DiagnosticsViewController: UIViewController {

    private let text = UITextView()
    private var body = ""

    init(body: String) {
        self.body = body
        super.init(nibName: nil, bundle: nil)
        title = "诊断"
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = UIColor(red: 0.06, green: 0.07, blue: 0.11, alpha: 1)
        text.text = body
        text.isEditable = false
        text.textColor = .white
        text.backgroundColor = UIColor(red: 0.09, green: 0.10, blue: 0.15, alpha: 1)
        text.font = .monospacedSystemFont(ofSize: 12, weight: .regular)
        text.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(text)
        NSLayoutConstraint.activate([
            text.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            text.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            text.topAnchor.constraint(equalTo: view.topAnchor),
            text.bottomAnchor.constraint(equalTo: view.bottomAnchor)
        ])
        navigationItem.rightBarButtonItem = UIBarButtonItem(
            title: "复制", style: .plain, target: self, action: #selector(copyAll))
        navigationItem.leftBarButtonItem = UIBarButtonItem(
            title: "关闭", style: .plain, target: self, action: #selector(close))
    }

    @objc private func copyAll() {
        UIPasteboard.general.string = body
        navigationItem.rightBarButtonItem?.title = "已复制"
    }

    @objc private func close() { dismiss(animated: true) }
}

/// `.xp3` 是游戏自己的包格式，系统不认识。Info.plist 里把它声明成 imported
/// type `com.galbox.xp3`，这里必须用**同一个标识符**（`importedAs:`，不能用
/// `UTType(filenameExtension:)` —— 那是系统已知类型的查表，查不到就是 nil，
/// 正是 M28x 之前「data.xp3 在选择器里变灰」的一半原因）。
extension UTType {
    static let galboxXp3 = UTType(importedAs: "com.galbox.xp3")
}

/// 选择器允许选什么。`.item` 留着兜底（任何文件都能选，老路径不变），
/// 自定义类型排在前面，系统才会把 .xp3 当成「这个 App 能收的文件」。
enum GalBoxFileTypes {
    static var importable: [UTType] {
        var types: [UTType] = [.galboxXp3]
        if let zip = UTType("public.zip-archive") { types.append(zip) }
        types.append(.item)
        return types
    }
}

/// 「在文件里点开 data.xp3 → 用 GalBox 打开」这条路：AppDelegate 收到 URL 时
/// UI 可能还没起来，所以先存进 pending，等 Library 出现时取走。
enum GalBoxExternalOpen {
    static let notification = Notification.Name("GalBoxOpenExternalURLs")
    private static var pending: [URL] = []
    private static let lock = NSLock()

    static func deliver(_ urls: [URL]) {
        lock.lock()
        pending.append(contentsOf: urls)
        lock.unlock()
        DispatchQueue.main.async {
            NotificationCenter.default.post(name: notification, object: nil)
        }
    }

    static func take() -> [URL] {
        lock.lock()
        defer { lock.unlock() }
        let urls = pending
        pending = []
        return urls
    }
}

final class LibraryViewController: UIViewController, UITableViewDataSource,
                                   UITableViewDelegate, UIDocumentPickerDelegate {

    private let table = UITableView(frame: .zero, style: .insetGrouped)
    private var items: [PackageItem] = []

    /// 包上写死的构建标记（tools/build_native.sh 注入到 Info.plist 的 GalBoxBuild）。
    /// 真机上第一眼看这里就知道装的是哪一版，不用猜「到底装了没装」。
    static var buildTag: String {
        (Bundle.main.object(forInfoDictionaryKey: "GalBoxBuild") as? String) ?? "dev"
    }

    static let engineNames: [String: String] = [
        "kirikiri": "Kirikiri / XP3",
        "onscripter": "ONScripter / NSA",
        "renpy": "Ren'Py",
        "kag-script": "KAG 剧本",
        "unknown": "未识别"
    ]

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "GalBox 原生"
        view.backgroundColor = UIColor(red: 0.06, green: 0.07, blue: 0.11, alpha: 1)

        navigationItem.rightBarButtonItem = UIBarButtonItem(
            barButtonSystemItem: .add, target: self, action: #selector(importPackage))
        // M298：「在文件里点 data.xp3 → 用 GalBox 打开」这条路。
        navigationItem.leftBarButtonItem = UIBarButtonItem(
            title: "诊断", style: .plain, target: self, action: #selector(showDiagnostics))

        let header = UILabel()
        header.text = "iOS 多引擎 Galgame 播放器 · 原生 C++ 内核\n构建 \(Self.buildTag) · 可直接选游戏文件夹原地读取（不拷贝）"
        header.numberOfLines = 0
        header.textColor = .secondaryLabel
        header.font = .systemFont(ofSize: 13)
        header.textAlignment = .center
        header.frame = CGRect(x: 0, y: 0, width: 300, height: 60)
        table.tableHeaderView = header

        table.register(UITableViewCell.self, forCellReuseIdentifier: "cell")
        table.dataSource = self
        table.delegate = self
        table.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(table)
        NSLayoutConstraint.activate([
            table.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            table.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            table.topAnchor.constraint(equalTo: view.topAnchor),
            table.bottomAnchor.constraint(equalTo: view.bottomAnchor)
        ])
        reload()

        // M298：「在文件里点 data.xp3 → 用 GalBox 打开」这条路。
        NotificationCenter.default.addObserver(
            self, selector: #selector(drainExternalOpen),
            name: GalBoxExternalOpen.notification, object: nil)
    }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        drainExternalOpen()
    }

    /// 冷启动时 AppDelegate 先把 URL 存进 pending，UI 起来后这里取走；
    /// 热启动（App 已经在后台）则靠通知直接触发。
    @objc private func drainExternalOpen() {
        let urls = GalBoxExternalOpen.take()
        guard !urls.isEmpty else { return }
        Self.log("external open n=\(urls.count) first=\(urls.first?.lastPathComponent ?? "-")")
        importPicked(urls)
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        reload()
    }

    private func documentsURL() -> URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    /// 导入过程逐行落盘到 Documents/galbox-import.log：真机出问题时不用截图猜，
    /// 直接把日志拖出来。
    static func log(_ line: String) {
        let url = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("galbox-import.log")
        let stamp = DateFormatter()
        stamp.dateFormat = "HH:mm:ss"
        let text = "[\(stamp.string(from: Date()))] \(line)\n"
        if let data = text.data(using: .utf8) {
            if let h = try? FileHandle(forWritingTo: url) {
                defer { try? h.close() }
                _ = try? h.seekToEnd()
                try? h.write(contentsOf: data)
            } else {
                try? data.write(to: url)
            }
        }
    }

    private func reload() {
        var found: [PackageItem] = []

        // Bundled sample package so the app is playable immediately after install.
        if let demo = Bundle.main.path(forResource: "demo-game", ofType: "xp3") {
            found.append(PackageItem(title: "内置演示 · 星屑来信",
                                     source: .path(demo), engine: "kirikiri",
                                     detail: "随 App 附带的合法 XP3 夹具，含 .ks 剧本与压缩图片"))
        }

        // ① 原地读取的书签（没拷贝，不占第二份空间）
        for p in PackageBookmarks.shared.all {
            found.append(PackageItem(title: p.name, source: .bookmark(p.id), engine: p.engine,
                                     detail: (p.isFolder ? "文件夹" : "XP3") + " · 原地读取（未拷贝）"))
        }

        // ② Documents 里的拷贝（老路径 + 网盘退回拷贝的情况）
        let fm = FileManager.default
        let root = documentsURL()
        let names = (try? fm.contentsOfDirectory(atPath: root.path)) ?? []
        for name in names.sorted() {
            let path = root.appendingPathComponent(name).path
            var isDir: ObjCBool = false
            guard fm.fileExists(atPath: path, isDirectory: &isDir) else { continue }
            if isDir.boolValue {
                if name.hasSuffix(".app") || name == "saves" || name.hasPrefix(".") { continue }
                let engine = GBEngineBridge.detectEngine(atPath: path)
                let count = (try? fm.contentsOfDirectory(atPath: path).count) ?? 0
                found.append(PackageItem(title: name, source: .path(path), engine: engine,
                                         detail: "文件夹 · \(count) 个条目"))
            } else if name.lowercased().hasSuffix(".xp3") {
                let attrs = try? fm.attributesOfItem(atPath: path)
                let bytes = (attrs?[.size] as? NSNumber)?.int64Value ?? 0
                found.append(PackageItem(title: name, source: .path(path), engine: "kirikiri",
                                         detail: String(format: "XP3 归档 · %.1f MB", Double(bytes) / 1048576.0)))
            }
        }
        items = found
        table.reloadData()
    }

    @objc private func importPackage() {
        Self.log("tap add build=\(Self.buildTag)")
        // 关键：iPad 上「.item + .folder」混在一起等于「打开」模式 —— 点文件夹会
        // 导航进去，而不是选中它，delegate 永远不回调，看起来就是「点了没反应」。
        // 选文件夹必须用纯 .folder（这时点文件夹=选中，导航栏出现「打开」按钮）。
        // M299：拷贝 / 原位两条路都摆出来。2.31 GB 的 data.xp3 用「拷进 App」
        // 等于再占 2.31 GB，而且是系统整包拷（慢、网盘还可能中途断）；
        // 原位连接只存一个 security-scoped bookmark，一个字节都不拷。
        let sheet = UIAlertController(
            title: "添加游戏",
            message: "原位连接：不拷贝，直接读原位置（适合大包）。\n"
                   + "拷进 App：把包搬进来（最稳，网盘位置必须走这条）。",
            preferredStyle: .actionSheet)
        sheet.addAction(UIAlertAction(title: "游戏文件夹 · 原位连接（不拷贝）", style: .default) { [weak self] _ in
            self?.presentPicker(folders: true, inPlace: true)
        })
        sheet.addAction(UIAlertAction(title: "游戏文件夹 · 拷进 App", style: .default) { [weak self] _ in
            self?.presentPicker(folders: true, inPlace: false)
        })
        sheet.addAction(UIAlertAction(title: ".xp3 / .zip 文件 · 原地读取（不拷贝）", style: .default) { [weak self] _ in
            self?.presentPicker(folders: false, inPlace: true)
        })
        sheet.addAction(UIAlertAction(title: ".xp3 / .zip 文件 · 拷进 App", style: .default) { [weak self] _ in
            self?.presentPicker(folders: false, inPlace: false)
        })
        sheet.addAction(UIAlertAction(title: "取消", style: .cancel))
        sheet.popoverPresentationController?.barButtonItem = navigationItem.rightBarButtonItem
        present(sheet, animated: true)
    }

    private func presentPicker(folders: Bool, inPlace: Bool = false) {
        // 文件夹模式有个反直觉的坑：选择器会直接停在**上次进过的那一层**（比如
        // 已经身在 open. 里面），这时点右上「打开」是没有选中项、所以什么都不会
        // 发生 —— 看起来就是「点了没反应」。所以先讲清楚：
        // 1) 进入目录后要点左上返回上一级；2) 单点文件夹本身（变蓝/打勾）再点打开。
        let tips = UIAlertController(
            title: "选文件夹的两个关键动作",
            message: "1. 如果已经进到游戏目录里，先点左上角返回上一级；\n"
                   + "2. 单点文件夹本身（变蓝＝已选中），再点右上「打开」。\n"
                   + "在目录**里面**点「打开」不会有反应，因为那时没有选中任何文件夹。\n\n"
                   + (inPlace
                      ? "这条路**不拷贝**：只记一个书签，读的是原位置。"
                        + "所以文件别挪走、别改名。"
                      : "点「打开」后系统会先把整包拷进 App（这一段由系统画进度条），"
                        + "拷完 App 里会立刻出现条目。"),
            preferredStyle: .alert)
        tips.addAction(UIAlertAction(title: "知道了", style: .default) { [weak self] _ in
            self?.showSystemPicker(folders: folders, inPlace: inPlace)
        })
        present(tips, animated: true)
    }

    private func showSystemPicker(folders: Bool, inPlace: Bool) {
        // asCopy: true 不是「我们想多拷一份」，而是**唯一能拿到交付的模式**：
        // asCopy: false（原地打开）要求来源支持 in-place，而游戏目录常常在别的
        // App 的容器里（百度网盘 HD / 其它模拟器），系统会直接判失败并回调
        // documentPickerWasCancelled —— 真机日志里连续 5 次都是 cancelled、一次
        // didPick 都没有，就是这个原因。改成 true 后由系统负责把东西拷进临时区
        // （它自己画进度），我们再同卷 move 到 Documents，几乎不花时间。
        // M298：文件模式下把**我们自己声明的 .xp3 类型**放进去。只给 `.item`
        // 时，某些 provider（尤其目录在别的 App 容器里、文件又特别大）会把
        // data.xp3 显示成灰色不可点 —— 系统认为「没有 App 认领这个类型」。
        // 文件夹模式仍然只认 .folder（选目录是另一条路）。
        // M299：inPlace 时 asCopy 必须是 false —— 那样拿到的才是原始 URL
        // （带 security scope），我们存书签、直接 fopen；true 会先让系统拷一份，
        // 2.31 GB 的包在网盘位置基本等于必然失败。
        pendingInPlace = inPlace
        let picker = UIDocumentPickerViewController(
            forOpeningContentTypes: folders ? [.folder] : GalBoxFileTypes.importable,
            asCopy: !inPlace)
        picker.allowsMultipleSelection = true
        picker.delegate = self
        Self.log("present picker folders=\(folders)")
        // 从 alert / action sheet 的 button handler 里同步 present，系统常常因为
        // 「上一个 presentation 还没收尾」而把这次 present 丢掉（或被吞掉回调）。
        // 让出一个 runloop 再弹。
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { [weak self] in
            guard let self = self else { return }
            Self.log("present now folders=\(folders)")
            self.present(picker, animated: true)
        }
    }

    func documentPickerWasCancelled(_ controller: UIDocumentPickerViewController) {
        Self.log("picker cancelled inPlace=\(pendingInPlace)")
        dismissOverlay()
        if pendingInPlace {
            // 原位模式最常见的就是这个：来源不支持原地打开（网盘/别的 App 容器），
            // 系统直接回 cancelled，一句提示都没有。
            showMessage("这个位置不支持原地打开",
                        "系统没有把文件交出来（常见于网盘、别的 App 容器里的文件）。\n"
                        + "换成「拷进 App」那条路再试一次。")
        }
    }

    // MARK: - 添加游戏：先试原地读取，读不出来才拷贝（拷贝走带进度条那条路）

    private var importOverlay: ImportHUD?

    /// 本次选择器是「原位连接」还是「拷进 App」。delegate 回调里拿不到这个信息，
    /// 只能在弹选择器时记下来（同一时刻只有一个选择器在跑）。
    private var pendingInPlace = false

    private func addOverlay(_ hud: ImportHUD, cancel token: ImportCancelToken) {
        hud.onCancel = {
            hud.update(fraction: 0, caption: "正在取消…", detail: "已拷贝的部分会留着，下次接着拷")
            token.cancel()
        }
        view.addSubview(hud)
        NSLayoutConstraint.activate([
            hud.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            hud.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            hud.topAnchor.constraint(equalTo: view.topAnchor),
            hud.bottomAnchor.constraint(equalTo: view.bottomAnchor)
        ])
        importOverlay = hud
    }

    private func dismissOverlay() {
        importOverlay?.removeFromSuperview()
        importOverlay = nil
    }

    func documentPicker(_ controller: UIDocumentPickerViewController,
                        didPickDocumentsAt urls: [URL]) {
        Self.log("didPick n=\(urls.count) first=\(urls.first?.lastPathComponent ?? "-") inPlace=\(pendingInPlace)")
        if pendingInPlace { linkPicked(urls) } else { importPicked(urls) }
    }

    /// M299：原位连接 —— 只存 security-scoped bookmark，一个字节都不拷。
    /// 之后每次打开都靠 `PackageBookmarks.resolve` 重新解析（文件被挪走就失效，
    /// 那时会提示重新添加）。
    private func linkPicked(_ urls: [URL]) {
        let fm = FileManager.default
        var added: [String] = []
        var failed: [String] = []
        for url in urls where !url.lastPathComponent.hasPrefix(".") {
            let scoped = url.startAccessingSecurityScopedResource()
            defer { if scoped { url.stopAccessingSecurityScopedResource() } }
            var isDir: ObjCBool = false
            fm.fileExists(atPath: url.path, isDirectory: &isDir)
            let name = url.lastPathComponent
            let engine = isDir.boolValue ? GBEngineBridge.detectEngine(atPath: url.path) : "kirikiri"
            guard let bm = PackageBookmarks.shared.makeBookmark(url) else {
                Self.log("link fail \(name)（系统没给书签）")
                failed.append(name)
                continue
            }
            PackageBookmarks.shared.add(LinkedPackage(id: UUID().uuidString, name: name,
                                                      bookmark: bm, engine: engine,
                                                      isFolder: isDir.boolValue, addedAt: Date()))
            Self.log("link ok \(name) dir=\(isDir.boolValue) engine=\(engine)")
            added.append(name)
        }
        reload()
        if !failed.isEmpty {
            showMessage("有几项没连上",
                        "系统没给这些位置书签：\n" + failed.joined(separator: "\n")
                        + "\n\n常见于网盘/别的 App 容器。换成「拷进 App」那条再试一次。")
        } else if !added.isEmpty {
            showMessage("已连接（未拷贝）",
                        added.joined(separator: "\n") + "\n\n以后直接从列表点开，读的是原位置。")
        }
    }

    /// 真正干活的那条路：选择器选中、以及「文件里点开 → 用 GalBox 打开」共用。
    /// 外部来的 URL 带 security scope，必须先 startAccessing 才能读。
    private func importPicked(_ urls: [URL]) {
        // 外部打开（「用 GalBox 打开」）给的 URL 带 security scope，必须持有到
        // **拷贝真正做完**为止 —— 所以 stop 放在异步块里，不能放在本函数出口
        // （本函数提交完就返回了，那时还在拷）。
        let scoped = urls.filter { $0.startAccessingSecurityScopedResource() }
        let picked = urls.filter { !$0.lastPathComponent.hasPrefix(".") }
        guard !picked.isEmpty else { return }

        let hud = ImportHUD()
        let token = ImportCancelToken()
        hud.update(fraction: 0, caption: "正在接收…",
                   detail: "系统已经把选定内容拷到临时区，这里只做一次同卷移动")
        addOverlay(hud, cancel: token)

        let fm = FileManager.default
        let docs = documentsURL()

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            defer { for u in scoped { u.stopAccessingSecurityScopedResource() } }
            guard let self = self else { return }
            var imported: [String] = []
            var failure: String?
            var receivedBytes: Int64 = 0
            var totalBytes: Int64 = 0

            // 先量一遍总量（只是元数据，快；真读不出来也有超时兜底）
            for url in picked {
                var isDir: ObjCBool = false
                fm.fileExists(atPath: url.path, isDirectory: &isDir)
                let size = (Timed.run(20) {
                    isDir.boolValue
                        ? FileImport.plan(for: url, isDirectory: true).bytes
                        : Int64((try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0)
                }) ?? 0
                totalBytes += size
            }

            for (idx, url) in picked.enumerated() {
                if token.isCancelled { failure = "已取消"; break }
                var isDir: ObjCBool = false
                fm.fileExists(atPath: url.path, isDirectory: &isDir)
                let stem = url.lastPathComponent
                let dest = docs.appendingPathComponent(stem, isDirectory: isDir.boolValue)
                let itemBytes = (Timed.run(20) {
                    isDir.boolValue
                        ? FileImport.plan(for: url, isDirectory: true).bytes
                        : Int64((try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0)
                }) ?? 0
                Self.log("receive \(stem) isDir=\(isDir.boolValue) bytes=\(itemBytes)")

                do {
                    try? fm.removeItem(at: dest)
                    let base = receivedBytes
                    do {
                        // 同卷 move 是瞬时完成，不产生第二次拷贝
                        try fm.moveItem(at: url, to: dest)
                        receivedBytes = base + itemBytes
                        DispatchQueue.main.async {
                            hud.update(fraction: totalBytes > 0
                                       ? Double(receivedBytes) / Double(totalBytes) : 1,
                                       caption: "已接收 \(stem)",
                                       detail: "\(FileImport.humanBytes(receivedBytes)) / \(FileImport.humanBytes(totalBytes))")
                        }
                    } catch {
                        // 跨卷或 provider 不支持 move：退回分块拷贝（带字节进度）
                        Self.log("move failed -> copy \(stem)")
                        var lastEmit: CFAbsoluteTime = 0
                        let onBytes: (Int64, String) -> Void = { done, file in
                            let now = CFAbsoluteTimeGetCurrent()
                            guard now - lastEmit > 0.1 || done == itemBytes else { return }
                            lastEmit = now
                            receivedBytes = base + done
                            let fraction = totalBytes > 0
                                ? min(0.999, Double(receivedBytes) / Double(totalBytes))
                                : (Double(idx) + Double(done) / Double(max(itemBytes, 1)) / Double(picked.count))
                            DispatchQueue.main.async {
                                hud.update(fraction: fraction, caption: "导入 \(stem)",
                                           detail: "\(FileImport.humanBytes(receivedBytes)) / \(FileImport.humanBytes(totalBytes))\n\(file)")
                            }
                        }
                        if isDir.boolValue {
                            try FileImport.copyTree(url, toDir: dest, token: token, onBytes: onBytes)
                        } else {
                            try FileImport.copyFile(url, to: dest, token: token, onBytes: onBytes)
                        }
                        receivedBytes = base + itemBytes
                    }
                    imported.append(stem)
                    Self.log("received ok \(stem)")
                } catch ImportError.cancelled {
                    failure = "已取消"
                    break
                } catch {
                    failure = error.localizedDescription
                    Self.log("receive fail \(stem) err=\(error.localizedDescription)")
                    break
                }
            }

            DispatchQueue.main.async {
                self.dismissOverlay()
                self.reload()
                Self.log("receive done imported=\(imported.count) failure=\(failure ?? "-") bytes=\(receivedBytes)")
                if let failure = failure {
                    self.showMessage("导入中断", failure)
                } else if imported.isEmpty {
                    self.showMessage("导入", "没有收到可导入的内容。")
                } else {
                    let names = imported.map { n -> String in
                        let path = docs.appendingPathComponent(n).path
                        return "\(n)（\(Self.engineNames[GBEngineBridge.detectEngine(atPath: path)] ?? "未识别")）"
                    }
                    self.showMessage("已导入", names.joined(separator: "、"))
                }
            }
        }
    }

    /// 拷贝兜底：1 MB 分块 + 字节级进度 + 后台任务 + 断点续拷。
    private func runCopy(_ urls: [URL], hud: ImportHUD, token: ImportCancelToken,
                         linkedCount: Int, slowProvider: Bool = false) {
        Self.log("copystart n=\(urls.count) names=\(urls.map { $0.lastPathComponent }.joined(separator: ","))")
        let fm = FileManager.default
        let docs = documentsURL()
        // 切到别的 App 后被系统挂起前，争取多跑一会儿；到期就停手，半截目录留着续拷。
        let bgTask = UIApplication.shared.beginBackgroundTask(withName: "galbox-import") {
            token.cancel()
        }

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            for url in urls { _ = url.startAccessingSecurityScopedResource() }

            var totalBytes: Int64 = 0
            var hasZip = false
            for url in urls {
                if url.pathExtension.lowercased() == "zip" { hasZip = true; continue }
                var isDir: ObjCBool = false
                guard fm.fileExists(atPath: url.path, isDirectory: &isDir) else { continue }
                totalBytes += (Timed.run(12) {
                    FileImport.plan(for: url, isDirectory: isDir.boolValue)
                } ?? FileImport.Plan()).bytes
            }

            let slots = Double(urls.count)
            var doneBytes: Int64 = 0
            var imported: [String] = []
            var failure: String?
            let started = CFAbsoluteTimeGetCurrent()

            func overallFraction(_ idx: Int, _ itemFraction: Double) -> Double {
                if hasZip { return (Double(idx) + itemFraction) / slots }
                guard totalBytes > 0 else { return (Double(idx) + itemFraction) / slots }
                return min(0.999, Double(doneBytes) / Double(totalBytes))
            }

            for (idx, url) in urls.enumerated() {
                if token.isCancelled { failure = "已取消"; break }
                let isZip = url.pathExtension.lowercased() == "zip"
                let stem = isZip ? url.deletingPathExtension().lastPathComponent
                                 : url.lastPathComponent
                let dest = docs.appendingPathComponent(stem, isDirectory: true)
                var isDir: ObjCBool = false
                fm.fileExists(atPath: url.path, isDirectory: &isDir)

                do {
                    if isZip {
                        try? fm.removeItem(at: dest)   // zip 无法续拷
                        var lastEmit: CFAbsoluteTime = 0
                        _ = try ZipArchive.extract(url, to: dest) { done, total, name in
                            let now = CFAbsoluteTimeGetCurrent()
                            guard now - lastEmit > 0.1 || done == total else { return }
                            lastEmit = now
                            let itemFraction = Double(done) / Double(max(total, 1))
                            let fraction = overallFraction(idx, itemFraction)
                            DispatchQueue.main.async {
                                hud.update(fraction: fraction,
                                           caption: "解压中 \(done)/\(total)",
                                           detail: name)
                            }
                        }
                        imported.append(stem)
                    } else {
                        let base = doneBytes
                        let itemBytes = FileImport.plan(for: url, isDirectory: isDir.boolValue).bytes
                        var lastEmit: CFAbsoluteTime = 0
                        let onBytes: (Int64, String) -> Void = { itemDone, file in
                            let now = CFAbsoluteTimeGetCurrent()
                            doneBytes = base + itemDone
                            guard now - lastEmit > 0.1 || itemDone == itemBytes else { return }
                            lastEmit = now
                            let fraction = overallFraction(idx, itemBytes > 0
                                                           ? Double(itemDone) / Double(itemBytes) : 1)
                            let elapsed = max(now - started, 0.001)
                            let speed = Double(doneBytes) / elapsed
                            let detail: String
                            if totalBytes > 0 && itemBytes > 0 && speed > 1 {
                                let remain = Double(max(totalBytes - doneBytes, 0)) / speed
                                detail = "\(FileImport.humanBytes(doneBytes)) / \(FileImport.humanBytes(totalBytes))"
                                    + " · \(FileImport.humanBytes(Int64(speed)))/s"
                                    + " · 剩余 \(FileImport.humanDuration(remain))\n" + file
                            } else {
                                detail = "\(file) · \(FileImport.humanBytes(doneBytes))"
                            }
                            DispatchQueue.main.async {
                                hud.update(fraction: fraction, caption: "导入 \(stem)", detail: detail)
                            }
                        }
                        if isDir.boolValue {
                            try FileImport.copyTree(url, toDir: dest, token: token, onBytes: onBytes)
                        } else {
                            try fm.createDirectory(at: docs, withIntermediateDirectories: true)
                            try FileImport.copyFile(url, to: dest, token: token, onBytes: onBytes)
                        }
                        doneBytes = base + itemBytes
                        imported.append(stem)
                    }
                } catch ImportError.cancelled {
                    failure = "已暂停：已拷贝的部分留着，再导同一个会接着拷"
                    break
                } catch {
                    failure = error.localizedDescription
                    break
                }
            }

            for url in urls { url.stopAccessingSecurityScopedResource() }
            Self.log("copyend imported=\(imported.count) failure=\(failure ?? "-") bytes=\(doneBytes)/\(totalBytes)")

            DispatchQueue.main.async {
                UIApplication.shared.endBackgroundTask(bgTask)
                self.dismissOverlay()
                self.reload()
                if let failure = failure {
                    self.showMessage("导入中断", failure)
                } else if imported.isEmpty && linkedCount == 0 {
                    self.showMessage("导入",
                        "没有可导入的内容（请选择 .xp3 / .zip 或整个游戏文件夹）。")
                } else {
                    let engines = imported.map { name -> String in
                        let path = docs.appendingPathComponent(name).path
                        return "\(name)（\(Self.engineNames[GBEngineBridge.detectEngine(atPath: path)] ?? "未识别")）"
                    }
                    var parts: [String] = []
                    if linkedCount > 0 { parts.append("原地读取 \(linkedCount) 个（未拷贝）") }
                    if !engines.isEmpty { parts.append("已拷贝 " + engines.joined(separator: "、")) }
                    self.showMessage("添加完成", parts.joined(separator: "\n"))
                }
            }
        }
    }

    /// 点开时读不出来 → 当场给「拷进 App」，而不是让用户回去重新添加。
    private func offerCopy(_ p: LinkedPackage, url: URL) {
        let a = UIAlertController(
            title: "这个位置读不出来",
            message: "「\(p.name)」在网盘/云端，占位文件不能直接播。\n"
                   + "拷进 App 就能玩；拷到一半断了，再导一次会接着拷。",
            preferredStyle: .alert)
        a.addAction(UIAlertAction(title: "拷贝进 App", style: .default) { [weak self] _ in
            guard let self = self else { return }
            let hud = ImportHUD()
            let token = ImportCancelToken()
            hud.update(fraction: 0, caption: "开始拷贝 \(p.name)…",
                       detail: "网盘会先把文件真正下载下来，这段进度条会先停一会儿")
            self.addOverlay(hud, cancel: token)
            self.runCopy([url], hud: hud, token: token, linkedCount: 0, slowProvider: true)
        })
        a.addAction(UIAlertAction(title: "取消", style: .cancel))
        present(a, animated: true)
    }

    @objc private func showDiagnostics() {
        var lines: [String] = []
        lines.append("构建: \(Self.buildTag)")
        let docs = documentsURL()
        let names = (try? FileManager.default.contentsOfDirectory(atPath: docs.path)) ?? []
        lines.append("Documents: \(docs.path)")
        lines.append("Documents 条目数: \(names.count)")
        lines.append("\n书签（原地读取）: \(PackageBookmarks.shared.all.count) 个")
        for p in PackageBookmarks.shared.all {
            lines.append("· \(p.name) \(p.isFolder ? "[文件夹]" : "[文件]")")
        }
        lines.append("\n— galbox-import.log 末 40 行 —")
        lines.append(contentsOf: Self.recentLog(40))
        let vc = DiagnosticsViewController(body: lines.joined(separator: "\n"))
        present(UINavigationController(rootViewController: vc), animated: true)
    }

    /// 读日志末 n 行（文件不在了就返回提示）。
    static func recentLog(_ n: Int) -> [String] {
        let url = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("galbox-import.log")
        guard let text = try? String(contentsOf: url, encoding: .utf8) else { return ["(还没有日志)"] }
        return Array(text.split(separator: "\n").suffix(n)).map(String.init)
    }

    private func showMessage(_ title: String, _ msg: String) {
        let a = UIAlertController(title: title, message: msg, preferredStyle: .alert)
        a.addAction(UIAlertAction(title: "好", style: .default))
        present(a, animated: true)
    }

    // MARK: - table

    func numberOfSections(in tableView: UITableView) -> Int { 1 }

    func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
        items.count
    }

    func tableView(_ tableView: UITableView,
                   cellForRowAt indexPath: IndexPath) -> UITableViewCell {
        let cell = tableView.dequeueReusableCell(withIdentifier: "cell", for: indexPath)
        let item = items[indexPath.row]
        var cfg = cell.defaultContentConfiguration()
        cfg.text = item.title
        cfg.secondaryText = (Self.engineNames[item.engine] ?? item.engine) + " · " + item.detail
        cfg.image = UIImage(systemName: item.engine == "kirikiri" ? "gamecontroller.fill" : "folder.fill")
        cfg.imageProperties.tintColor = UIColor(red: 0.45, green: 0.74, blue: 1.0, alpha: 1)
        cell.contentConfiguration = cfg
        cell.accessoryType = .disclosureIndicator
        cell.backgroundColor = UIColor(red: 0.11, green: 0.13, blue: 0.19, alpha: 1)
        return cell
    }

    func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
        tableView.deselectRow(at: indexPath, animated: true)
        let item = items[indexPath.row]
        switch item.source {
        case .path(let path):
            // 真运行：打开包 → 执行包自己的 startup.tjs → 由游戏自己的
            // MainWindow / MessageLayer 建窗口、排版、出字，宿主只负责把
            // 场景图画上屏、把触摸换成点击。GameViewController 的“子集解析”
            // 留在长按菜单里当调试用，不再是从列表点进去的默认行为。
            let vc = VisualSceneViewController()
            vc.playsKAG = true
            vc.packagePath = path
            navigationController?.pushViewController(vc, animated: true)
        case .bookmark(let id):
            guard let p = PackageBookmarks.shared.all.first(where: { $0.id == id }),
                  let url = PackageBookmarks.shared.resolve(p) else {
                showMessage("打不开这个位置",
                            "书签已失效（文件可能被挪走或删掉了），请重新添加一次。")
                PackageBookmarks.shared.remove(id: id)
                reload()
                return
            }
            guard url.startAccessingSecurityScopedResource() else {
                showMessage("没有读取权限", "系统拒绝了这个位置的访问授权，请重新添加一次。")
                return
            }
            let hud = ImportHUD()
            let token = ImportCancelToken()
            hud.update(fraction: 0, caption: "正在打开 \(p.name)…",
                       detail: "网盘位置的占位文件最多等 6 秒，超时就会问你要不要拷进 App")
            addOverlay(hud, cancel: token)
            Self.log("open \(p.name) path=\(url.path)")
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                guard let self = self else { return }
                let t0 = CFAbsoluteTimeGetCurrent()
                let readable = Timed.run(14) {
                    PackageProbe.playableRoot(url, isFolder: p.isFolder) != nil
                } ?? false
                Self.log("probe \(p.name) readable=\(readable) ms=\(Int((CFAbsoluteTimeGetCurrent() - t0) * 1000))")
                DispatchQueue.main.async {
                    self.dismissOverlay()
                    if readable {
                        let vc = VisualSceneViewController()
                        vc.playsKAG = true
                        vc.packagePath = url.path
                        vc.title = item.title
                        self.navigationController?.pushViewController(vc, animated: true)
                    } else {
                        url.stopAccessingSecurityScopedResource()
                        self.offerCopy(p, url: url)
                    }
                }
            }
        }
    }
}
