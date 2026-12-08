import UIKit
import UniformTypeIdentifiers

private struct PackageItem {
    let title: String
    let path: String
    let engine: String
    let detail: String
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
            card.widthAnchor.constraint(lessThanOrEqualToConstant: 360),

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

    /// 整个文件夹逐文件拷贝，保留子目录结构。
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

final class LibraryViewController: UIViewController, UITableViewDataSource,
                                   UITableViewDelegate, UIDocumentPickerDelegate {

    private let table = UITableView(frame: .zero, style: .insetGrouped)
    private var items: [PackageItem] = []

    private static let engineNames: [String: String] = [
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

        let header = UILabel()
        header.text = "iOS 多引擎 Galgame 播放器 · 原生 C++ 内核\n可导入 .xp3 / .zip，也可直接选整个游戏文件夹（zip 自动解压），按特征文件判定引擎后启动"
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
    }

    override func viewWillAppear(_ animated: Bool) {
        super.viewWillAppear(animated)
        reload()
    }

    private func documentsURL() -> URL {
        FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    private func reload() {
        var found: [PackageItem] = []

        // Bundled sample package so the app is playable immediately after install.
        if let demo = Bundle.main.path(forResource: "demo-game", ofType: "xp3") {
            found.append(PackageItem(title: "内置演示 · 星屑来信",
                                     path: demo, engine: "kirikiri",
                                     detail: "随 App 附带的合法 XP3 夹具，含 .ks 剧本与压缩图片"))
        }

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
                found.append(PackageItem(title: name, path: path, engine: engine,
                                         detail: "文件夹 · \(count) 个条目"))
            } else if name.lowercased().hasSuffix(".xp3") {
                let attrs = try? fm.attributesOfItem(atPath: path)
                let bytes = (attrs?[.size] as? NSNumber)?.int64Value ?? 0
                found.append(PackageItem(title: name, path: path, engine: "kirikiri",
                                         detail: String(format: "XP3 归档 · %.1f MB", Double(bytes) / 1048576.0)))
            }
        }
        items = found
        table.reloadData()
    }

    @objc private func importPackage() {
        let picker = UIDocumentPickerViewController(forOpeningContentTypes: [.item, .folder])
        picker.allowsMultipleSelection = true
        picker.delegate = self
        present(picker, animated: true)
    }

    // MARK: - import（后台跑，全程可视化进度；.xp3 / 普通文件 / 整个文件夹 / .zip 四种都在这一条路）

    private var importOverlay: ImportHUD?

    func documentPicker(_ controller: UIDocumentPickerViewController,
                        didPickDocumentsAt urls: [URL]) {
        let picked = urls.filter { !$0.lastPathComponent.hasPrefix(".") }
        guard !picked.isEmpty else { return }

        let hud = ImportHUD()
        let token = ImportCancelToken()
        hud.onCancel = {
            hud.update(fraction: 0, caption: "正在取消…", detail: "已拷贝的部分会被删掉")
            token.cancel()
        }
        hud.update(fraction: 0, caption: "正在统计导入内容…", detail: "")
        view.addSubview(hud)
        NSLayoutConstraint.activate([
            hud.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            hud.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            hud.topAnchor.constraint(equalTo: view.topAnchor),
            hud.bottomAnchor.constraint(equalTo: view.bottomAnchor)
        ])
        importOverlay = hud

        let fm = FileManager.default
        let docs = documentsURL()

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard let self = self else { return }
            for url in picked { _ = url.startAccessingSecurityScopedResource() }

            // 1) 统计总量：文件夹逐文件累加字节，zip 只能按条目数报
            var totalBytes: Int64 = 0
            var hasZip = false
            for url in picked {
                if url.pathExtension.lowercased() == "zip" { hasZip = true; continue }
                var isDir: ObjCBool = false
                guard fm.fileExists(atPath: url.path, isDirectory: &isDir) else { continue }
                totalBytes += FileImport.plan(for: url, isDirectory: isDir.boolValue).bytes
            }

            let slots = Double(picked.count)
            var doneBytes: Int64 = 0
            var imported: [String] = []
            var failure: String?
            let started = CFAbsoluteTimeGetCurrent()

            func overallFraction(_ idx: Int, _ itemFraction: Double) -> Double {
                if hasZip { return (Double(idx) + itemFraction) / slots }
                guard totalBytes > 0 else { return (Double(idx) + itemFraction) / slots }
                return min(0.999, Double(doneBytes) / Double(totalBytes))
            }

            for (idx, url) in picked.enumerated() {
                if token.isCancelled { failure = "已取消"; break }
                let isZip = url.pathExtension.lowercased() == "zip"
                let stem = isZip ? url.deletingPathExtension().lastPathComponent
                                 : url.lastPathComponent
                let dest = docs.appendingPathComponent(stem, isDirectory: true)
                var isDir: ObjCBool = false
                fm.fileExists(atPath: url.path, isDirectory: &isDir)

                do {
                    try? fm.removeItem(at: dest)
                    if isZip {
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
                    try? fm.removeItem(at: dest)
                    failure = "已取消（未完成的拷贝已删除）"
                    break
                } catch {
                    try? fm.removeItem(at: dest)
                    failure = error.localizedDescription
                    break
                }
            }

            for url in picked { url.stopAccessingSecurityScopedResource() }

            DispatchQueue.main.async {
                self.importOverlay?.removeFromSuperview()
                self.importOverlay = nil
                self.reload()
                if let failure = failure {
                    self.showMessage("导入中断", failure)
                } else if imported.isEmpty {
                    self.showMessage("导入",
                        "没有可导入的内容（请选择 .xp3 / .zip 或整个游戏文件夹）。")
                } else {
                    let engines = imported.map { name -> String in
                        let path = docs.appendingPathComponent(name).path
                        return "\(name)（\(Self.engineNames[GBEngineBridge.detectEngine(atPath: path)] ?? "未识别")）"
                    }
                    self.showMessage("导入完成", "已导入 " + engines.joined(separator: "、"))
                }
            }
        }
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
        let vc = GameViewController(packagePath: item.path, title: item.title)
        navigationController?.pushViewController(vc, animated: true)
    }
}
