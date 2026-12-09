import UIKit
import AVFoundation

/// Pure UIKit renderer backed by the C++ engine; no web runtime of any kind.
final class GameViewController: UIViewController, UITableViewDataSource, UITableViewDelegate {

    private let packagePath: String
    private let gameTitle: String

    // Audio sink. The C++ engine decodes and mixes; this only owns the
    // AVAudioEngine that pulls the PCM.
    private let audioOut = GameAudioOutput()
    private var muted = false
    private var restoreVolume: Float = 1.0
    private let muteButton = UIButton(type: .system)

    private let bgView = UIImageView()
    /// Second background layer: the incoming picture fades in over this one, so
    /// a `crossfade` transition never shows a single frame of blank/old frame.
    private let bgNextView = UIImageView()
    private var bgCurrentName = ""
    private var bgImageCache: [String: UIImage] = [:]
    // Live animation state per layer (xpos/ypos/zoomx/zoomy/fade/visvalue).
    // Character layers are keyed by device name, so two people on screen keep
    // their own pose.
    private var charSprites: [String: String] = [:]
    /// Manual slots are 0..2, the rolling autosave lives in slot 3.
    private let autoSlot = 3
    private var autoLines = 0
    private var charLayers: [String: UIImageView] = [:]
    private var charAnimState: [String: [String: Double]] = [:]
    private var bgAnimState: [String: Double] = [:]
    private let fgView = UIImageView()
    private let clockLabel = UILabel()
    private let nameLabel = UILabel()
    private let textLabel = UILabel()
    private let textBox = UIView()
    private let choiceStack = UIStackView()
    private let toolBar = UIStackView()
    private let endPanel = UIView()
    private let endLabel = UILabel()
    private let toastLabel = UILabel()

    // 第三步：场景选择器。真实游戏把剧情编译成几十个 .scn，由包内的
    // scenelist.scn 列出 869 条（章节标题 + 起始标签）。这个面板让用户
    // 直接跳到任意一章，而不是只能顺序播放。
    private let scenePanel = UIView()
    private let sceneTable = UITableView()
    private var sceneRows: [[String: Any]] = []

    private var step: [String: Any] = [:]
    private var fullText = ""
    private var fullRich: NSAttributedString?
    private var shown = 0
    private var typeTimer: Timer?
    private var autoTimer: Timer?
    private var skipTimer: Timer?
    private var autoOn = false
    private var skipOn = false

    init(packagePath: String, title: String) {
        self.packagePath = packagePath
        self.gameTitle = title
        super.init(nibName: nil, bundle: nil)
    }
    required init?(coder: NSCoder) { fatalError("init(coder:) is not supported") }

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = UIColor(red: 0.04, green: 0.05, blue: 0.09, alpha: 1)
        navigationController?.setNavigationBarHidden(true, animated: false)
        buildUI()
        applySettings()
        audioOut.start()
        if let err = audioOut.lastError { toast(err) }
        NotificationCenter.default.addObserver(
            self, selector: #selector(onAudioInterruption(_:)),
            name: AVAudioSession.interruptionNotification, object: nil)
        openPackage()
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        stopAllTimers()
        audioOut.stop()
        navigationController?.setNavigationBarHidden(false, animated: animated)
    }

    // MARK: - audio

    @objc private func onAudioInterruption(_ note: Notification) {
        guard let raw = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt,
              let type = AVAudioSession.InterruptionType(rawValue: raw) else { return }
        audioOut.handleInterruption(type == .began)
    }

    private func updateMuteIcon() {
        let name = muted ? "speaker.slash.fill" : "speaker.wave.2.fill"
        let img = UIImage(systemName: name)?
            .withTintColor(.white.withAlphaComponent(0.9), renderingMode: .alwaysOriginal)
        muteButton.setImage(img, for: .normal)
    }

    @objc private func onToggleMute() {
        muted.toggle()
        if muted {
            restoreVolume = Float(GBEngineBridge.masterVolume())
            GBEngineBridge.setMasterVolume(0.0)
        } else {
            GBEngineBridge.setMasterVolume(Double(restoreVolume > 0 ? restoreVolume : 1.0))
        }
        updateMuteIcon()
        toast(muted ? "已静音" : "声音已开启")
    }

    @objc private func onAudioInfoPress(_ g: UILongPressGestureRecognizer) {
        if g.state == .began { onAudioInfo() }
    }

    /// Long-press the speaker icon to see what the mixer is actually doing —
    /// the fastest way to tell "no audio because the track failed to decode"
    /// from "no audio because this scene has no BGM".
    @objc private func onAudioInfo() {
        let s = GBEngineBridge.audioStatus()
        let bgm = (s["bgmName"] as? String) ?? ""
        let secs = (s["bgmSeconds"] as? Double) ?? 0
        let len = (s["bgmLength"] as? Double) ?? 0
        let voice = (s["voiceName"] as? String) ?? ""
        let err = (s["lastError"] as? String) ?? ""
        var parts: [String] = []
        if (s["bgm"] as? Bool) == true {
            parts.append(String(format: "BGM %@ %.0f/%.0fs", bgm, secs, len))
        } else {
            parts.append("BGM 未播放")
        }
        if (s["voice"] as? Bool) == true { parts.append("语音 \(voice)") }
        parts.append("音量 \(Int(GBEngineBridge.masterVolume() * 100))%")
        if !err.isEmpty { parts.append(err) }
        toast(parts.joined(separator: " | "))
    }

    // MARK: - UI

    private func buildUI() {
        bgView.contentMode = .scaleAspectFill
        bgView.clipsToBounds = true
        bgView.backgroundColor = UIColor(red: 0.10, green: 0.14, blue: 0.28, alpha: 1)
        bgView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(bgView)

        bgNextView.contentMode = .scaleAspectFill
        bgNextView.clipsToBounds = true
        bgNextView.alpha = 0
        bgNextView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(bgNextView)

        fgView.contentMode = .scaleAspectFit
        fgView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(fgView)

        let topBar = UIView()
        topBar.backgroundColor = UIColor.black.withAlphaComponent(0.28)
        topBar.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(topBar)

        clockLabel.text = "9:41   ●●● 100%"
        clockLabel.textColor = .white
        clockLabel.font = .monospacedDigitSystemFont(ofSize: 13, weight: .semibold)
        clockLabel.textAlignment = .center
        clockLabel.translatesAutoresizingMaskIntoConstraints = false
        topBar.addSubview(clockLabel)

        muteButton.translatesAutoresizingMaskIntoConstraints = false
        muteButton.addTarget(self, action: #selector(onToggleMute), for: .touchUpInside)
        muteButton.isExclusiveTouch = true
        updateMuteIcon()
        topBar.addSubview(muteButton)
        let infoPress = UILongPressGestureRecognizer(target: self, action: #selector(onAudioInfoPress(_:)))
        infoPress.minimumPressDuration = 0.7
        muteButton.addGestureRecognizer(infoPress)

        textBox.backgroundColor = UIColor.black.withAlphaComponent(0.62)
        textBox.layer.cornerRadius = 16
        textBox.layer.borderWidth = 1
        textBox.layer.borderColor = UIColor.white.withAlphaComponent(0.18).cgColor
        textBox.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(textBox)

        nameLabel.textColor = UIColor(red: 0.56, green: 0.82, blue: 1.0, alpha: 1)
        nameLabel.font = .boldSystemFont(ofSize: 16)
        nameLabel.translatesAutoresizingMaskIntoConstraints = false
        textBox.addSubview(nameLabel)

        textLabel.textColor = .white
        textLabel.font = .systemFont(ofSize: 17)
        textLabel.numberOfLines = 0
        textLabel.translatesAutoresizingMaskIntoConstraints = false
        textBox.addSubview(textLabel)

        choiceStack.axis = .vertical
        choiceStack.spacing = 10
        choiceStack.alignment = .fill
        choiceStack.distribution = .fillEqually
        choiceStack.translatesAutoresizingMaskIntoConstraints = false
        choiceStack.isHidden = true
        view.addSubview(choiceStack)

        toolBar.axis = .horizontal
        toolBar.distribution = .fillEqually
        toolBar.spacing = 6
        toolBar.translatesAutoresizingMaskIntoConstraints = false
        for (title, sel) in [("返回", #selector(onBack)), ("存档", #selector(onSave)),
                             ("读档", #selector(onLoad)), ("历史", #selector(onHistory)),
                             ("章节", #selector(onChapters)),
                             ("AUTO", #selector(onAuto)), ("SKIP", #selector(onSkip))] {
            let b = UIButton(type: .system)
            b.setTitle(title, for: .normal)
            b.titleLabel?.font = .systemFont(ofSize: 12, weight: .semibold)
            b.setTitleColor(.white, for: .normal)
            b.backgroundColor = UIColor.white.withAlphaComponent(0.14)
            b.layer.cornerRadius = 8
            b.addTarget(self, action: sel, for: .touchUpInside)
            toolBar.addArrangedSubview(b)
        }
        view.addSubview(toolBar)

        buildScenePanel()
        buildFloatingButtons()

        endPanel.backgroundColor = UIColor(red: 0.08, green: 0.09, blue: 0.15, alpha: 0.95)
        endPanel.layer.cornerRadius = 18
        endPanel.isHidden = true
        endPanel.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(endPanel)
        endLabel.textColor = .white
        endLabel.textAlignment = .center
        endLabel.numberOfLines = 0
        endLabel.font = .systemFont(ofSize: 18, weight: .semibold)
        endLabel.translatesAutoresizingMaskIntoConstraints = false
        endPanel.addSubview(endLabel)
        let again = UIButton(type: .system)
        again.setTitle("返回游戏库", for: .normal)
        again.addTarget(self, action: #selector(onBack), for: .touchUpInside)
        again.translatesAutoresizingMaskIntoConstraints = false
        endPanel.addSubview(again)

        toastLabel.textColor = .white
        toastLabel.backgroundColor = UIColor.black.withAlphaComponent(0.75)
        toastLabel.layer.cornerRadius = 10
        toastLabel.clipsToBounds = true
        toastLabel.textAlignment = .center
        toastLabel.font = .systemFont(ofSize: 13)
        toastLabel.alpha = 0
        toastLabel.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(toastLabel)

        let safe = view.safeAreaLayoutGuide
        NSLayoutConstraint.activate([
            bgView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            bgView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            bgView.topAnchor.constraint(equalTo: view.topAnchor),
            bgView.bottomAnchor.constraint(equalTo: view.bottomAnchor),

            bgNextView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            bgNextView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            bgNextView.topAnchor.constraint(equalTo: view.topAnchor),
            bgNextView.bottomAnchor.constraint(equalTo: view.bottomAnchor),

            fgView.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            fgView.widthAnchor.constraint(equalTo: view.widthAnchor, multiplier: 0.78),
            fgView.heightAnchor.constraint(equalTo: view.heightAnchor, multiplier: 0.58),
            fgView.bottomAnchor.constraint(equalTo: textBox.topAnchor, constant: -6),

            topBar.leadingAnchor.constraint(equalTo: view.leadingAnchor),
            topBar.trailingAnchor.constraint(equalTo: view.trailingAnchor),
            topBar.topAnchor.constraint(equalTo: view.topAnchor),
            topBar.bottomAnchor.constraint(equalTo: safe.topAnchor, constant: 26),
            clockLabel.leadingAnchor.constraint(equalTo: topBar.leadingAnchor),
            clockLabel.trailingAnchor.constraint(equalTo: topBar.trailingAnchor),
            clockLabel.bottomAnchor.constraint(equalTo: topBar.bottomAnchor, constant: -4),

            muteButton.trailingAnchor.constraint(equalTo: topBar.trailingAnchor, constant: -10),
            muteButton.centerYAnchor.constraint(equalTo: clockLabel.centerYAnchor),
            muteButton.widthAnchor.constraint(equalToConstant: 36),
            muteButton.heightAnchor.constraint(equalToConstant: 30),

            toolBar.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 10),
            toolBar.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -10),
            toolBar.bottomAnchor.constraint(equalTo: safe.bottomAnchor, constant: -6),
            toolBar.heightAnchor.constraint(equalToConstant: 38),

            textBox.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 12),
            textBox.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -12),
            textBox.bottomAnchor.constraint(equalTo: toolBar.topAnchor, constant: -10),
            textBox.heightAnchor.constraint(equalToConstant: 148),

            nameLabel.leadingAnchor.constraint(equalTo: textBox.leadingAnchor, constant: 18),
            nameLabel.topAnchor.constraint(equalTo: textBox.topAnchor, constant: 12),
            nameLabel.trailingAnchor.constraint(equalTo: textBox.trailingAnchor, constant: -18),
            textLabel.leadingAnchor.constraint(equalTo: textBox.leadingAnchor, constant: 18),
            textLabel.trailingAnchor.constraint(equalTo: textBox.trailingAnchor, constant: -18),
            textLabel.topAnchor.constraint(equalTo: nameLabel.bottomAnchor, constant: 8),
            textLabel.bottomAnchor.constraint(lessThanOrEqualTo: textBox.bottomAnchor, constant: -12),

            choiceStack.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 28),
            choiceStack.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -28),
            choiceStack.bottomAnchor.constraint(equalTo: textBox.topAnchor, constant: -14),

            endPanel.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            endPanel.centerYAnchor.constraint(equalTo: view.centerYAnchor),
            endPanel.widthAnchor.constraint(equalToConstant: 280),
            endPanel.heightAnchor.constraint(equalToConstant: 170),
            endLabel.leadingAnchor.constraint(equalTo: endPanel.leadingAnchor, constant: 18),
            endLabel.trailingAnchor.constraint(equalTo: endPanel.trailingAnchor, constant: -18),
            endLabel.topAnchor.constraint(equalTo: endPanel.topAnchor, constant: 28),
            again.centerXAnchor.constraint(equalTo: endPanel.centerXAnchor),
            again.bottomAnchor.constraint(equalTo: endPanel.bottomAnchor, constant: -18),

            toastLabel.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            toastLabel.bottomAnchor.constraint(equalTo: toolBar.topAnchor, constant: -16),
            toastLabel.widthAnchor.constraint(greaterThanOrEqualToConstant: 160),
            toastLabel.heightAnchor.constraint(equalToConstant: 30)
        ])

        view.addGestureRecognizer(UITapGestureRecognizer(target: self, action: #selector(onTap)))
    }

    // MARK: - package / script

    /// 真实 Kirikiri 包的 first.ks 常是 UTF-16LE（带 BOM），自制切片可能是
    /// UTF-8，早期游戏还有 Shift-JIS。按 BOM 优先、UTF-8 次之的顺序解码。
    private func decodeScript(_ data: Data) -> String? {
        if data.starts(with: [0xFF, 0xFE]) {
            return String(data: data, encoding: .utf16LittleEndian)
        }
        if data.starts(with: [0xFE, 0xFF]) {
            return String(data: data, encoding: .utf16BigEndian)
        }
        if data.starts(with: [0xEF, 0xBB, 0xBF]) {
            return String(data: data.dropFirst(3), encoding: .utf8)
        }
        if let utf8 = String(data: data, encoding: .utf8), !utf8.isEmpty { return utf8 }
        return String(data: data, encoding: .shiftJIS)
    }

    /// XP3 索引里分隔符可能是 '\' 或 '/'；先按 Kirikiri 常见启动路径精确找，
    /// 再退化成关键字匹配，避免真实包里 sysscn\first.ks 被随便一个 .ks 抢先。
    private func findScript(in files: [[String: Any]]) -> String? {
        var byNormalized: [String: String] = [:]
        for f in files {
            guard let name = f["name"] as? String else { continue }
            let normalized = name.replacingOccurrences(of: "\\", with: "/").lowercased()
            byNormalized[normalized] = name
        }
        for preferred in ["sysscn/first.ks", "sysscn/start.ks",
                          "scenario/first.ks", "scenario/start.ks",
                          "first.ks", "start.ks"] {
            if let original = byNormalized[preferred] { return original }
        }
        for f in files {
            let n = f["name"] as? String ?? ""
            if n.lowercased().hasSuffix(".ks") &&
               (n.localizedCaseInsensitiveContains("first") ||
                n.localizedCaseInsensitiveContains("main") ||
                n.localizedCaseInsensitiveContains("start")) { return n }
        }
        for f in files {
            let n = f["name"] as? String ?? ""
            if n.lowercased().hasSuffix(".ks") { return n }
        }
        return nil
    }

    private func openPackage() {
        guard GBEngineBridge.openPackage(atPath: packagePath) else {
            showError("无法打开游戏包：\(GBEngineBridge.lastError())")
            return
        }
        // A new package means new pictures: the cache and the "already shown"
        // marker belong to the old one.
        bgImageCache.removeAll()
        bgCurrentName = ""
        resetAnimationLayers()
        autoLines = 0
        let files = GBEngineBridge.fileList()
        let isTJS2 = GBEngineBridge.hasTJS2Startup()
        toast("包内 \(files.count) 个文件 · Kirikiri XP3")

        // M1c：真跑一次 vendored TJS2，把结果直接显示在界面上。
        // 完整字典进设备日志，toast 只放关键指标（label 是单行定高的）。
        let smoke = GBEngineBridge.tjs2SmokeTest()
        NSLog("[GalBox][TJS2] %@", smoke)
        let smokeOK = (smoke["ok"] as? Bool) ?? false
        let diag: String
        if smokeOK {
            let ver = smoke["version"] as? String ?? "?"
            let evalValue = smoke["eval"] as? Int ?? -1
            let rd = smoke["hostReadDelta"] as? Int ?? 0
            let wr = smoke["hostWriteDelta"] as? Int ?? 0
            diag = "TJS2 \(ver) ✓ eval=\(evalValue) · 宿主读\(rd)/写\(wr)"
                 + (isTJS2 ? " · startup.tjs 待 M2" : "")
        } else {
            diag = "TJS2 未就绪：" + ((smoke["reason"] as? String) ?? "未知原因")
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.9) { [weak self] in
            self?.toast(diag)
        }

        // M2c：官方 startup.tjs → system/Initialize.tjs 原文真跑一次，把
        // 「执行到哪一句、为什么停」变成界面上看得见的东西。
        // 必须放后台队列：Initialize.tjs 会递归加载整串系统脚本，
        // 上次导入卡死就是主线程同步干活导致的。结果里只取计数与停点，
        // 完整 JSON 进设备日志。
        if isTJS2 {
            DispatchQueue.global(qos: .userInitiated).async {
                let r = GBEngineBridge.tjs2ExecStartup()
                NSLog("[GalBox][M2d] %@", r)
                let paths = r["autoPathCount"] as? Int ?? 0
                let notices = r["debugNotices"] as? Int ?? 0
                let ticks = r["tickCalls"] as? Int ?? 0
                // M2d：createAppLock 能通过 = 官方脚本里那句
                // System.exePath.replace(/[^A-Za-z]/g,'_') 真的算出来了。
                let locked = r["appLock"] as? Bool ?? false
                // M2e-1：官方 system/*.tjs 全量在位后，能读到几个脚本由
                // HostBridge 的 scriptTrace 计数暴露（不是「没报错就算读到」）。
                let scripts = r["scriptsRead"] as? Int ?? 0
                let block = r["fatalBlock"] as? String ?? ""
                let line = r["fatalLine"] as? Int ?? -1
                var why = r["fatalException"] as? String ?? ""
                if why.isEmpty { why = r["fatal"] as? String ?? "" }
                if why.isEmpty { why = r["lastScriptError"] as? String ?? "" }
                // M51：失败先说人话，原文只用作兜底。
                if let diag = r["diagnosis"] as? [String: Any],
                   let friendly = diag["friendly"] as? String,
                   !friendly.isEmpty {
                    why = friendly
                }
                if why.count > 34 { why = String(why.prefix(34)) + "…" }
                var msg = "KAG 初始化：autoPath \(paths) · 脚本 \(scripts) · notice \(notices) · tick \(ticks)"
                if locked { msg += " · 正则✓" }
                if scripts >= 4 { msg += " · 系统脚本✓" }
                // M2e-2：Layer 骨架装上后，官方脚本类才真正能实例化。
                if (r["layerSkeleton"] as? String) != nil { msg += " · Layer✓" }
                // M2e-3：Window 骨架装上后，官方 KAGWindow 类才真正能实例化。
                if (r["windowSkeleton"] as? String) != nil { msg += " · Window✓" }
                if !why.isEmpty {
                    let shortBlock = (block as NSString).lastPathComponent
                    msg += "，停在 \(shortBlock):\(line) \(why)"
                }
                DispatchQueue.main.asyncAfter(deadline: .now() + 3.7) { [weak self] in
                    self?.toast(msg)
                }
            }
        }

        // 编译场景优先：这类包（scenelist.scn + 近百本 *.ks.scn）的剧情全在
        // 编译剧本里，`.ks` 只剩系统脚本（start.ks 通篇是 @loadplugin / @if /
        // [emb]）。以前先挑 .ks 用子集 parser 播，屏幕上就会出现
        // `@loadplugin module=extrans.dll ...` 这种“乱码”——那其实是命令行。
        // 有 scenelist.scn 就从第 1 章真正开演。
        let chapters = GBEngineBridge.scnList()
        if let first = chapters.first,
           let path = first["archivePath"] as? String, !path.isEmpty,
           GBEngineBridge.loadScn(atPath: path,
                                  startLabel: first["target"] as? String ?? "",
                                  lang: GalBoxSettings.langIndex) {
            let title = first["title"] as? String ?? ""
            toast(title.isEmpty ? "载入编译剧本 · 第 1 章" : "载入第 1 章：\(title)")
            render(GBEngineBridge.currentStep())
            return
        }

        guard let name = findScript(in: files),
              let data = GBEngineBridge.data(forFile: name),
              let text = decodeScript(data), !text.isEmpty else {
            // 完整引擎执行第二步：没有可直接播放的 .ks 时，回退到编译场景
            // .scn —— 由 C++ ScnEngine 直接解析 PSB 并翻译成 KagScript 执行，
            // 不再依赖 Python 预处理切片。中文对白取 language[2]。
            if GBEngineBridge.loadScnFromPackage(lang: GalBoxSettings.langIndex) {
                toast("载入编译场景（.scn → 引擎直读）")
                render(GBEngineBridge.currentStep())
                return
            }
            if isTJS2 {
                showError("检测到 TJS2 启动脚本（startup.tjs）。官方启动链前四段已打通：Scripts.execStorage（执行包内 .tjs）、Storages 自动路径（含 Shift-JIS 解码）、System / Debug 原生类、RegExp 正则（std::regex 实现）—— 官方 Initialize.tjs 原文能一路执行过配置检查与 createAppLock 的正则替换。随后又把官方 kag3/template/system/ 的 28 个文件按原始字节全量纳入自测，并用自写的纯脚本 Layer / Window 骨架让官方脚本类真正能实例化 —— 官方启动链现在能真实读到 15 个系统脚本，停在 MainWindow.tjs 缺 VK_* 键码常量。后面还要 AsyncTrigger 等原生类、事件循环与渲染/音频回调面（目前的骨架不渲染、不解码图片，离出画面还差很远）。商业游戏仍无法运行，包内也没有可直接播放的 .ks 剧本。")
            } else {
                showError("包内没有可运行的 .ks / .scn 剧本")
            }
            return
        }
        toast("载入剧本：\(name)")
        guard GBEngineBridge.loadScript(text) else {
            showError("剧本解析失败：\(GBEngineBridge.lastError())")
            return
        }
        render(GBEngineBridge.currentStep())
        // isTJS2 的提示已并入上方 TJS2 冒烟 toast，避免连续两条互相覆盖。
    }

    private func render(_ raw: [String: Any]) {
        step = raw
        let type = raw["type"] as? String ?? "Error"
        endPanel.isHidden = true

        if (raw["clearPage"] as? Bool) == true { textLabel.text = ""; fullRich = nil }
        if let bg = raw["bg"] as? String, !bg.isEmpty {
            applyBackground(bg, trans: raw["trans"] as? String ?? "",
                            ms: raw["transMs"] as? Int ?? 0)
        }
        if let img = raw["image"] as? String, !img.isEmpty {
            applyCharacter(img, sprite: raw["sprite"] as? String ?? "",
                           layer: raw["layer"] as? String ?? "0")
        } else if let hide = raw["sprite"] as? String, hide == "hide",
                  let layer = raw["layer"] as? String, !layer.isEmpty {
            applyCharacter("", sprite: "hide", layer: layer)
        }
        if let a = raw["animSprite"] as? String, !a.isEmpty {
            applyAnimationPayload(a)
        }

        if type == "Error" {
            showError(raw["message"] as? String ?? "未知引擎错误")
            return
        }
        nameLabel.text = (type == "Narr") ? "旁白" : (raw["who"] as? String ?? "")
        nameLabel.isHidden = (type == "End")
        let text = raw["text"] as? String ?? ""
        startTyping(text, runs: raw["runs"] as? [[String: Any]] ?? [])

        // Rolling autosave: long sessions die with the app otherwise, and the
        // manual slots need a decision every time.
        if type == "Say" || type == "Narr" {
            autoLines += 1
            if autoLines % 25 == 0 { saveQuiet(autoSlot) }
        }

        let opts = raw["options"] as? [String] ?? []
        if type == "Choice" && !opts.isEmpty { showChoices(opts) } else { hideChoices() }
        if type == "End" {
            endLabel.text = "— 剧情结束 —\n" + (text.isEmpty ? gameTitle : text)
            endPanel.isHidden = false
            stopAllTimers()
        }
    }

    /// Shows a background picture.
    ///
    /// `trans` is the transition the compiled scenario asked for ("crossfade",
    /// "universal", "mosaic", "ripple"). Only its duration matters to us: a
    /// non-zero `ms` fades the new picture in over the old one, which is the
    /// difference between a hard cut and the 300 ms breathing of the original.
    private func applyBackground(_ name: String, trans: String, ms: Int) {
        // The snapshot repeats the same picture on every line, so 45 188 lines
        // would otherwise decode the same 1080p image 45 188 times.
        guard name != bgCurrentName else { return }

        guard let img = backgroundImage(name) else {
            // Sample packages carry placeholder bytes; keep a visible, stable
            // colour instead of a blank screen when a real PNG is unavailable.
            bgCurrentName = name
            UIView.performWithoutAnimation {
                self.bgNextView.alpha = 0
                self.bgView.image = nil
                self.bgView.backgroundColor = self.colorFor(name)
            }
            return
        }

        bgCurrentName = name
        let duration = (ms > 0 && !trans.isEmpty) ? Double(ms) / 1000.0 : 0.0
        if duration <= 0 {
            UIView.performWithoutAnimation { self.bgNextView.alpha = 0 }
            bgView.image = img
            return
        }
        bgNextView.image = img
        bgNextView.alpha = 0
        UIView.animate(withDuration: duration, delay: 0,
                       options: [.curveEaseInOut, .beginFromCurrentState]) {
            self.bgNextView.alpha = 1
        } completion: { _ in
            self.bgView.image = img
            self.bgNextView.image = nil
            self.bgNextView.alpha = 0
        }
    }

    /// Background decode cache. Eight full-screen images is a few tens of MB on
    /// a phone, and it removes every repeat decode from the tap path.
    private func backgroundImage(_ name: String) -> UIImage? {
        if let hit = bgImageCache[name] { return hit }
        guard let d = GBEngineBridge.data(forFile: name), let img = UIImage(data: d) else { return nil }
        if bgImageCache.count >= 8, let stale = bgImageCache.keys.first(where: { $0 != bgCurrentName }) {
            bgImageCache.removeValue(forKey: stale)
        }
        bgImageCache[name] = img
        return img
    }

    /// Keyframe animation, as emitted by the engine:
    ///   "レナ,xpos,0,150,300,move,0;bg,zoomx,100,120,500,move,0"
    /// The first field is the layer ("bg" or a device name), then property,
    /// from, to, duration in ms, handler kind and amplitude.
    /// KAG coordinates live in the 1280x720 stage space, so translation and the
    /// shake amplitude are scaled by the view's width.
    private struct AnimSeg {
        let scope: String
        let prop: String
        let from: Double
        let to: Double
        let ms: Int
        let kind: String
        let amp: Double
    }

    private func parseAnimation(_ s: String) -> [AnimSeg] {
        var out: [AnimSeg] = []
        for chunk in s.split(separator: ";") {
            let f = chunk.split(separator: ",").map(String.init)
            guard f.count >= 7, let from = Double(f[2]), let to = Double(f[3]),
                  let ms = Int(f[4]), let amp = Double(f[6]) else { continue }
            out.append(AnimSeg(scope: f[0], prop: f[1], from: from, to: to,
                               ms: ms, kind: f[5], amp: amp))
        }
        return out
    }

    /// Routes every segment to its own layer and animates it. The running
    /// values are kept per layer, so a line that only moves `ypos` keeps the
    /// `xpos` it already had instead of snapping back to zero.
    private func applyAnimationPayload(_ encoded: String) {
        var groups: [String: [AnimSeg]] = [:]
        for seg in parseAnimation(encoded) { groups[seg.scope, default: []].append(seg) }
        for (scope, segs) in groups {
            let isBg = (scope == "bg" || scope.isEmpty)
            let target = isBg ? bgView : characterLayer(scope)
            var state = isBg ? bgAnimState : (charAnimState[scope] ?? [:])
            applyAnimation(segs, to: target, state: &state)
            if isBg { bgAnimState = state } else { charAnimState[scope] = state }
        }
    }

    private func applyAnimation(_ segs: [AnimSeg], to view: UIView,
                                state: inout [String: Double]) {
        guard !segs.isEmpty else { return }
        var duration = 0.0
        var shake: AnimSeg?
        for seg in segs {
            if seg.kind == "sin" {
                shake = seg          // tremble: oscillation on top of the pose
                continue
            }
            state[seg.prop] = seg.to
            duration = max(duration, Double(seg.ms) / 1000.0)
        }

        // Stage space is 1280x720; use the screen, not the layer, so a layer
        // whose constraints have not been laid out yet still gets real units.
        let unit = (view.superview?.bounds.width ?? self.view.bounds.width) / 1280.0
        let tx = CGFloat(state["xpos"] ?? 0) * unit
        let ty = CGFloat(state["ypos"] ?? 0) * unit
        let sx = CGFloat((state["zoomx"] ?? 100) / 100.0)
        let sy = CGFloat((state["zoomy"] ?? 100) / 100.0)
        var transform = CGAffineTransform(translationX: tx, y: ty)
        transform = transform.scaledBy(x: sx, y: sy)
        let alpha = CGFloat((state["fade"] ?? state["visvalue"] ?? 100) / 100.0)

        let apply = {
            view.transform = transform
            view.alpha = alpha
        }
        if duration > 0 {
            UIView.animate(withDuration: duration, delay: 0,
                           options: [.curveEaseInOut, .beginFromCurrentState,
                                     .allowUserInteraction], animations: apply)
        } else {
            UIView.performWithoutAnimation(apply)
        }

        if let sh = shake, sh.ms > 0, sh.amp != 0 {
            let a = CAKeyframeAnimation(keyPath: "transform.translation.y")
            a.values = [0, CGFloat(sh.amp) * unit, CGFloat(-sh.amp) * unit, 0]
            a.duration = Double(sh.ms) / 1000.0
            a.isAdditive = true
            view.layer.add(a, forKey: "sin-shake")
        }
    }

    /// Drops every character layer and its pose: a new package or a load means
    /// different pictures and an arbitrary position in the script.
    private func resetAnimationLayers() {
        for (_, v) in charLayers { v.removeFromSuperview() }
        charLayers.removeAll()
        charAnimState.removeAll()
        bgAnimState.removeAll()
        fgView.isHidden = false
        fgView.transform = .identity
        fgView.alpha = 1
        bgView.transform = .identity
        bgView.alpha = 1
    }

    /// One character layer per device ("レナ", "芳乃", …). Kirikiri shows
    /// several characters at once; compositing them into one image leaves only
    /// the last speaker on screen, at a single position.
    private func characterLayer(_ device: String) -> UIImageView {
        if let v = charLayers[device] { return v }
        let v = UIImageView()
        v.contentMode = .scaleAspectFill
        v.clipsToBounds = true
        v.translatesAutoresizingMaskIntoConstraints = false
        // Same geometry as fgView, but kept under the dialogue UI (above the
        // background layers and below the chrome that is added later).
        view.insertSubview(v, aboveSubview: bgNextView)
        NSLayoutConstraint.activate([
            v.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            v.widthAnchor.constraint(equalTo: view.widthAnchor, multiplier: 0.78),
            v.heightAnchor.constraint(equalTo: view.heightAnchor, multiplier: 0.58),
            v.bottomAnchor.constraint(equalTo: textBox.topAnchor, constant: -6),
        ])
        charLayers[device] = v
        return v
    }

    /// Draws a character sprite.
    ///
    /// Kirikiri splits a sprite into layers: the outfit, the hair and one or
    /// more face layers selected by the scenario's (dress, face) pair. The
    /// engine reports the layer list, this method blends them on the canvas
    /// the character's layer table declares. `layer` is the device name; "0"
    /// (or empty) keeps the legacy single-layer path on fgView.
    private func applyCharacter(_ name: String, sprite: String, layer: String) {
        let view = (layer.isEmpty || layer == "0") ? fgView : characterLayer(layer)
        if sprite == "hide" {
            view.isHidden = true
            if !layer.isEmpty && layer != "0" {
                charSprites.removeValue(forKey: layer)
                charAnimState.removeValue(forKey: layer)
            }
            return
        }
        view.isHidden = false
        if !layer.isEmpty && layer != "0" { charSprites[layer] = sprite }
        if !sprite.isEmpty, let img = composeSprite(sprite) {
            view.image = img
            return
        }
        if let d = GBEngineBridge.data(forFile: name), let img = UIImage(data: d) {
            view.image = img
        } else if view === fgView {
            view.image = UIImage(systemName: "person.fill")?
                .withTintColor(.white.withAlphaComponent(0.35), renderingMode: .alwaysOriginal)
        }
    }

    /// Blends the sprite layers named by "file|dress|face|pose".
    private func composeSprite(_ params: String) -> UIImage? {
        let parts = params.split(separator: "|", maxSplits: 3).map(String.init)
        guard parts.count == 4 else { return nil }
        let layers = GBEngineBridge.spriteLayers(stand: parts[0], dress: parts[1], face: parts[2])
        guard !layers.isEmpty else { return nil }

        let canvas = GBEngineBridge.spriteCanvas(stand: parts[0])
        let width = (canvas["width"] as? Int) ?? 0
        let height = (canvas["height"] as? Int) ?? 0
        guard width > 0, height > 0 else { return nil }

        // Decode every layer first; a missing one means the sprite is broken.
        var images: [(UIImage, CGRect)] = []
        for layer in layers {
            guard let path = layer["path"] as? String,
                  let data = GBEngineBridge.data(forFile: path),
                  let img = UIImage(data: data) else { return nil }
            let left = CGFloat(layer["left"] as? Int ?? 0)
            let top = CGFloat(layer["top"] as? Int ?? 0)
            let w = CGFloat(layer["width"] as? Int ?? Int(img.size.width))
            let h = CGFloat(layer["height"] as? Int ?? Int(img.size.height))
            images.append((img, CGRect(x: left, y: top, width: w, height: h)))
        }

        let format = UIGraphicsImageRendererFormat.default()
        format.scale = 1
        format.opaque = false
        let renderer = UIGraphicsImageRenderer(size: CGSize(width: width, height: height),
                                              format: format)
        return renderer.image { ctx in
            for (img, rect) in images {
                img.draw(in: rect)
            }
        }
    }

    private func colorFor(_ seed: String) -> UIColor {
        var h: UInt64 = 0
        for u in seed.unicodeScalars { h = h &* 31 &+ UInt64(u.value) }
        let hue = CGFloat(h % 360) / 360.0
        return UIColor(hue: hue, saturation: 0.42, brightness: 0.28, alpha: 1)
    }

    // MARK: - choices / typing / progression

    private func showChoices(_ opts: [String]) {
        for v in choiceStack.arrangedSubviews {
            choiceStack.removeArrangedSubview(v)
            v.removeFromSuperview()
        }
        for (i, title) in opts.enumerated() {
            let b = UIButton(type: .system)
            b.setTitle(title, for: .normal)
            b.tag = i
            b.titleLabel?.font = .systemFont(ofSize: 16, weight: .semibold)
            b.setTitleColor(.white, for: .normal)
            b.backgroundColor = UIColor(red: 0.20, green: 0.36, blue: 0.62, alpha: 0.92)
            b.layer.cornerRadius = 12
            b.heightAnchor.constraint(equalToConstant: 46).isActive = true
            b.addTarget(self, action: #selector(onChoice(_:)), for: .touchUpInside)
            choiceStack.addArrangedSubview(b)
        }
        choiceStack.isHidden = false
    }

    private func hideChoices() { choiceStack.isHidden = true }

    @objc private func onChoice(_ sender: UIButton) {
        finishTyping()
        render(GBEngineBridge.choose(sender.tag))
    }

    private func startTyping(_ text: String, runs: [[String: Any]]) {
        typeTimer?.invalidate()
        fullText = text
        let rich = richText(text, runs: runs)
        fullRich = rich
        shown = 0
        textLabel.attributedText = NSAttributedString(string: "")
        let speed = UserDefaults.standard.double(forKey: "GalBoxTypeSpeed")
        let interval = speed > 0 ? speed : 0.028
        typeTimer = Timer.scheduledTimer(withTimeInterval: interval, repeats: true) { [weak self] t in
            guard let self = self else { t.invalidate(); return }
            self.shown += 1
            let total = self.fullRich?.length ?? 0
            let n = min(self.shown, total)
            if n > 0, let full = self.fullRich {
                self.textLabel.attributedText =
                    full.attributedSubstring(from: NSRange(location: 0, length: n))
            }
            if n >= total {
                t.invalidate()
                self.typeTimer = nil
            }
        }
    }

    /// Turns the engine's inline runs into an attributed string: colour, size,
    /// bold/italic/underline. Without this the label can only show one flat
    /// string, so every styling tag in the script is dropped.
    private func richText(_ text: String, runs: [[String: Any]]) -> NSAttributedString {
        let baseFont = textLabel.font ?? UIFont.systemFont(ofSize: 18)
        let baseColor = textLabel.textColor ?? .white
        let out = NSMutableAttributedString(string: text, attributes: [
            .font: baseFont, .foregroundColor: baseColor])
        guard !runs.isEmpty else { return out }

        var size = baseFont.pointSize
        var color = baseColor
        var bold = false, italic = false, underline = false
        var loc = 0
        let total = (text as NSString).length

        func attributes() -> [NSAttributedString.Key: Any] {
            var traits: UIFontDescriptor.SymbolicTraits = []
            if bold { traits.insert(.traitBold) }
            if italic { traits.insert(.traitItalic) }
            var font = baseFont
            if !traits.isEmpty, let d = baseFont.fontDescriptor.withSymbolicTraits(traits) {
                font = UIFont(descriptor: d, size: size)
            } else if size != baseFont.pointSize {
                font = UIFont(descriptor: baseFont.fontDescriptor, size: size)
            }
            var a: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: color]
            if underline { a[.underlineStyle] = NSUnderlineStyle.single.rawValue }
            return a
        }

        for run in runs {
            let kind = run["type"] as? String ?? "other"
            let body = run["text"] as? String ?? ""
            let attr = run["attr"] as? String ?? ""
            switch kind {
            case "text":
                let n = (body as NSString).length
                if n > 0, loc + n <= total {
                    out.addAttributes(attributes(), range: NSRange(location: loc, length: n))
                }
                loc += n
            case "color":
                color = colorFromTag(attr) ?? color
            case "size":
                if let v = Double(attr.trimmingCharacters(in: .whitespaces)), v > 0 { size = v }
            case "b":
                bold = attr.isEmpty || attr == "1" || attr == "true"
            case "i":
                italic = attr.isEmpty || attr == "1" || attr == "true"
            case "u":
                underline = attr.isEmpty || attr == "1" || attr == "true"
            default:
                break   // ruby/font: kept in the payload, not rendered yet
            }
        }
        return out
    }

    private func colorFromTag(_ tag: String) -> UIColor? {
        let t = tag.trimmingCharacters(in: .whitespaces)
        guard !t.isEmpty else { return nil }
        if t.hasPrefix("#") {
            var hex = String(t.dropFirst())
            if hex.count == 3 { hex = hex.map { "\($0)\($0)" }.joined() }
            guard hex.count == 6, let v = UInt32(hex, radix: 16) else { return nil }
            return UIColor(red: CGFloat((v >> 16) & 0xFF) / 255.0,
                           green: CGFloat((v >> 8) & 0xFF) / 255.0,
                           blue: CGFloat(v & 0xFF) / 255.0, alpha: 1)
        }
        switch t.lowercased() {
        case "red": return .systemRed
        case "blue": return .systemBlue
        case "green": return .systemGreen
        case "black": return .black
        case "white": return .white
        case "yellow": return .systemYellow
        case "gray", "grey": return .gray
        default: return nil
        }
    }

    private func finishTyping() {
        typeTimer?.invalidate()
        typeTimer = nil
        if let rich = fullRich { textLabel.attributedText = rich } else { textLabel.text = fullText }
    }

    @objc private func onTap() {
        if typeTimer != nil { finishTyping(); return }
        advanceOne()
    }

    private func advanceOne() {
        let t = step["type"] as? String ?? ""
        if t == "Choice" || t == "End" || t == "Error" { return }
        render(GBEngineBridge.advance())
    }

    // MARK: - floating entry points (settings / CG gallery)

    /// Two round buttons pinned under the top bar. The 9-button tool row has no
    /// room left, and these are the two screens a player opens mid-read.
    private func buildFloatingButtons() {
        let column = UIStackView()
        column.axis = .vertical
        column.spacing = 10
        column.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(column)

        for (icon, sel, label) in [("gearshape.fill", #selector(onSettings), "设置"),
                                   ("photo.on.rectangle", #selector(onCGGallery), "CG 图库"),
                                   ("play.rectangle.fill", #selector(onKAGPlay), "KAG 真跑")] {
            let b = UIButton(type: .system)
            b.setImage(UIImage(systemName: icon), for: .normal)
            b.tintColor = .white
            b.backgroundColor = UIColor.black.withAlphaComponent(0.45)
            b.layer.cornerRadius = 20
            b.accessibilityLabel = label
            b.addTarget(self, action: sel, for: .touchUpInside)
            b.widthAnchor.constraint(equalToConstant: 40).isActive = true
            b.heightAnchor.constraint(equalToConstant: 40).isActive = true
            column.addArrangedSubview(b)
        }

        NSLayoutConstraint.activate([
            column.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor, constant: -12),
            column.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor, constant: 40)
        ])
    }

    @objc private func onSettings() {
        let s = SettingsViewController()
        s.onChange = { [weak self] in self?.applySettings() }
        let nav = UINavigationController(rootViewController: s)
        nav.modalPresentationStyle = .formSheet
        present(nav, animated: true)
    }

    /// M4a：KAG 真跑。走官方 startup.tjs → Initialize.tjs → kag.process("first.ks")，
    /// 画面来自宿主场景图（VisualSceneView），点击推进由 tjs2AdvanceTap 驱动。
    /// 和本页的 .scn 播放是两条独立链路，M5 才做对比与合流。
    @objc private func onKAGPlay() {
        let vc = VisualSceneViewController()
        vc.playsKAG = true
        let nav = UINavigationController(rootViewController: vc)
        nav.modalPresentationStyle = .fullScreen
        present(nav, animated: true)
    }

    @objc private func onCGGallery() {
        let nav = UINavigationController(rootViewController: CGGalleryViewController())
        nav.modalPresentationStyle = .fullScreen
        present(nav, animated: true)
    }

    /// Pushes the stored preferences into the live UI. Called on entry and
    /// whenever the settings sheet changes something.
    private func applySettings() {
        let d = UserDefaults.standard
        let size = d.double(forKey: GalBoxSettings.fontSize)
        textLabel.font = .systemFont(ofSize: CGFloat(size > 0 ? size : 17))
        GBEngineBridge.setMasterVolume(d.double(forKey: GalBoxSettings.volume))
        // Re-render the current line so a font/colour change is visible at once.
        if typeTimer == nil, let rich = fullRich { textLabel.attributedText = rich }
    }

    // MARK: - toolbar
    // MARK: - scene catalogue (compiled .scn chapters)

    /// Builds the overlay that lists the game's compiled scenarios so the
    /// player can jump straight to a chapter instead of playing linearly.
    private func buildScenePanel() {
        scenePanel.backgroundColor = UIColor(red: 0.06, green: 0.07, blue: 0.12, alpha: 0.97)
        scenePanel.layer.cornerRadius = 16
        scenePanel.isHidden = true
        scenePanel.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(scenePanel)

        let header = UILabel()
        header.text = "章节"
        header.textColor = .white
        header.font = .systemFont(ofSize: 17, weight: .bold)
        header.translatesAutoresizingMaskIntoConstraints = false
        scenePanel.addSubview(header)

        let close = UIButton(type: .system)
        close.setTitle("关闭", for: .normal)
        close.setTitleColor(.white, for: .normal)
        close.addTarget(self, action: #selector(closeScenePanel), for: .touchUpInside)
        close.translatesAutoresizingMaskIntoConstraints = false
        scenePanel.addSubview(close)

        sceneTable.dataSource = self
        sceneTable.delegate = self
        sceneTable.register(UITableViewCell.self, forCellReuseIdentifier: "sceneCell")
        sceneTable.backgroundColor = .clear
        sceneTable.separatorStyle = .none
        sceneTable.rowHeight = 48
        sceneTable.translatesAutoresizingMaskIntoConstraints = false
        scenePanel.addSubview(sceneTable)

        NSLayoutConstraint.activate([
            header.topAnchor.constraint(equalTo: scenePanel.topAnchor, constant: 14),
            header.leadingAnchor.constraint(equalTo: scenePanel.leadingAnchor, constant: 16),
            close.trailingAnchor.constraint(equalTo: scenePanel.trailingAnchor, constant: -16),
            close.centerYAnchor.constraint(equalTo: header.centerYAnchor),
            sceneTable.topAnchor.constraint(equalTo: header.bottomAnchor, constant: 8),
            sceneTable.leadingAnchor.constraint(equalTo: scenePanel.leadingAnchor),
            sceneTable.trailingAnchor.constraint(equalTo: scenePanel.trailingAnchor),
            sceneTable.bottomAnchor.constraint(equalTo: scenePanel.bottomAnchor),
            scenePanel.centerXAnchor.constraint(equalTo: view.centerXAnchor),
            scenePanel.centerYAnchor.constraint(equalTo: view.centerYAnchor),
            scenePanel.widthAnchor.constraint(equalTo: view.widthAnchor, multiplier: 0.86),
            scenePanel.heightAnchor.constraint(equalTo: view.heightAnchor, multiplier: 0.72),
        ])
    }

    @objc private func onChapters() {
        stopAllTimers()
        let list = GBEngineBridge.scnList()
        // Only entries whose compiled scenario is actually in the package can
        // be started; the catalogue may mention files this build omits.
        sceneRows = list.filter { !($0["archivePath"] as? String ?? "").isEmpty }
        if sceneRows.isEmpty {
            toast("包内没有章节列表（scenelist.scn）")
            return
        }
        sceneTable.reloadData()
        scenePanel.isHidden = false
    }

    @objc private func closeScenePanel() {
        scenePanel.isHidden = true
    }

    @objc private func onBack() {
        GBEngineBridge.closePackage()
        navigationController?.popViewController(animated: true)
    }

    @objc private func onSave() {
        let a = UIAlertController(title: "存档", message: "选择槽位", preferredStyle: .actionSheet)
        for i in 0..<3 {
            a.addAction(UIAlertAction(title: "槽位 \(i + 1)", style: .default) { [weak self] _ in
                self?.saveSlot(i)
            })
        }
        a.addAction(UIAlertAction(title: "取消", style: .cancel))
        present(a, animated: true)
    }

    @objc private func onLoad() {
        let a = UIAlertController(title: "读档", message: "选择槽位", preferredStyle: .actionSheet)
        for i in 0..<3 {
            a.addAction(UIAlertAction(title: "槽位 \(i + 1)", style: .default) { [weak self] _ in
                self?.loadSlot(i)
            })
        }
        a.addAction(UIAlertAction(title: "自动存档", style: .default) { [weak self] _ in
            self?.loadSlot(self?.autoSlot ?? 3)
        })
        a.addAction(UIAlertAction(title: "取消", style: .cancel))
        present(a, animated: true)
    }

    @objc private func onHistory() {
        let h = GBEngineBridge.history()
        if h.isEmpty { toast("还没有历史记录"); return }
        let a = UIAlertController(title: "历史回放", message: nil, preferredStyle: .actionSheet)
        for (i, item) in h.suffix(12).enumerated() {
            let who = item["who"] as? String ?? ""
            let text = item["text"] as? String ?? ""
            let label = (who.isEmpty ? "" : who + "：") + text
            a.addAction(UIAlertAction(title: String(label.prefix(40)), style: .default) { [weak self] _ in
                guard let self = self else { return }
                let realIndex = h.count - min(h.count, 12) + i
                if GBEngineBridge.jump(toHistory: realIndex) {
                    self.render(GBEngineBridge.currentStep())
                }
            })
        }
        a.addAction(UIAlertAction(title: "取消", style: .cancel))
        present(a, animated: true)
    }

    @objc private func onAuto() {
        autoOn.toggle()
        autoTimer?.invalidate()
        if autoOn {
            let delay = max(0.5, UserDefaults.standard.double(forKey: GalBoxSettings.autoDelay))
            toast("AUTO 已开启（\(String(format: "%.1f", delay)) 秒/句）")
            autoTimer = Timer.scheduledTimer(withTimeInterval: delay, repeats: true) { [weak self] _ in
                guard let self = self else { return }
                if self.typeTimer != nil { self.finishTyping(); return }
                let t = self.step["type"] as? String ?? ""
                if t == "Choice" || t == "End" { self.onAuto(); return }
                self.advanceOne()
            }
        } else { toast("AUTO 已关闭") }
    }

    @objc private func onSkip() {
        skipOn.toggle()
        skipTimer?.invalidate()
        if skipOn {
            toast("SKIP：跳过已读文本")
            skipTimer = Timer.scheduledTimer(withTimeInterval: 0.09, repeats: true) { [weak self] _ in
                guard let self = self else { return }
                let visited = self.step["visited"] as? Bool ?? false
                let t = self.step["type"] as? String ?? ""
                if !visited || t == "Choice" || t == "End" {
                    self.skipOn = false
                    self.skipTimer?.invalidate()
                    self.toast("遇到未读文本，已停止跳过")
                    return
                }
                self.finishTyping()
                self.advanceOne()
            }
        } else { toast("SKIP 已关闭") }
    }

    private func saveSlot(_ i: Int) {
        do {
            let dir = try saveDir()
            let url = dir.appendingPathComponent("slot\(i).txt")
            try saveText().write(to: url, atomically: true, encoding: .utf8)
            toast(i >= autoSlot ? "已自动存档" : "已存到槽位 \(i + 1)")
        } catch { toast("存档失败：\(error.localizedDescription)") }
    }

    private func saveQuiet(_ i: Int) {
        do {
            let dir = try saveDir()
            try saveText().write(to: dir.appendingPathComponent("slot\(i).txt"),
                                  atomically: true, encoding: .utf8)
        } catch { /* autosave must never interrupt the reader */ }
    }

    /// Engine state plus what only the platform knows: which character images
    /// are on screen and where each of them sits. The engine save alone
    /// restored an empty stage.
    private func saveText() -> String {
        var s = GBEngineBridge.saveState()
        for (device, sprite) in charSprites where !sprite.isEmpty {
            var row = "\nGBCHAR \(device)|\(sprite)"
            if let pose = charAnimState[device] {
                for (k, v) in pose.sorted(by: { $0.key < $1.key }) {
                    row += String(format: "|%@=%.2f", k, v)
                }
            }
            s += row
        }
        return s
    }

    /// Rebuilds the character layers a save describes.
    private func restoreCharacters(_ lines: [String]) {
        for line in lines where line.hasPrefix("GBCHAR ") {
            let body = String(line.dropFirst(7))
            let parts = body.split(separator: "|").map(String.init)
            guard parts.count >= 2 else { continue }
            let device = parts[0]
            applyCharacter("", sprite: parts[1], layer: device)
            var pose: [String: Double] = [:]
            for extra in parts.dropFirst(2) {
                let kv = extra.split(separator: "=").map(String.init)
                if kv.count == 2, let v = Double(kv[1]) { pose[kv[0]] = v }
            }
            if !pose.isEmpty {
                charAnimState[device] = pose
                applyPose(device)
            }
        }
    }

    /// Sets a layer's transform/alpha straight from its saved pose, with no
    /// animation: a restored save must look like the frame it was taken at.
    private func applyPose(_ device: String) {
        guard let view = charLayers[device], let state = charAnimState[device] else { return }
        let unit = self.view.bounds.width / 1280.0
        let tx = CGFloat(state["xpos"] ?? 0) * unit
        let ty = CGFloat(state["ypos"] ?? 0) * unit
        var transform = CGAffineTransform(translationX: tx, y: ty)
        transform = transform.scaledBy(x: CGFloat((state["zoomx"] ?? 100) / 100.0),
                                       y: CGFloat((state["zoomy"] ?? 100) / 100.0))
        view.transform = transform
        view.alpha = CGFloat((state["fade"] ?? state["visvalue"] ?? 100) / 100.0)
    }

    private func loadSlot(_ i: Int) {
        do {
            let url = try saveDir().appendingPathComponent("slot\(i).txt")
            let s = try String(contentsOf: url, encoding: .utf8)
            let rows = s.split(separator: "\n").map(String.init)
            // GBAUDIO/GBLSE/GBCHAR belong to the platform; the engine gets the rest.
            let engineText = rows.filter { !$0.hasPrefix("GBCHAR ") }.joined(separator: "\n")
            if GBEngineBridge.restoreState(engineText) {
                // A load jumps to an arbitrary line; the "already shown" marker
                // must not make the restored background a no-op.
                bgCurrentName = ""
                resetAnimationLayers()
                render(GBEngineBridge.currentStep())
                restoreCharacters(rows)
                toast(i >= autoSlot ? "已读取自动存档" : "已读取槽位 \(i + 1)")
            } else { toast("读档失败：\(GBEngineBridge.lastError())") }
        } catch { toast("这个槽位还没有存档") }
    }

    private func saveDir() throws -> URL {
        let dir = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("saves", isDirectory: true)
        if !FileManager.default.fileExists(atPath: dir.path) {
            try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        }
        return dir
    }

    private func stopAllTimers() {
        typeTimer?.invalidate(); typeTimer = nil
        autoTimer?.invalidate(); autoTimer = nil
        skipTimer?.invalidate(); skipTimer = nil
        autoOn = false
        skipOn = false
    }

    private func toast(_ msg: String) {
        toastLabel.text = "  " + msg + "  "
        toastLabel.alpha = 1
        UIView.animate(withDuration: 0.35, delay: 1.4, options: .curveEaseOut) {
            self.toastLabel.alpha = 0
        }
    }

    private func showError(_ msg: String) {
        nameLabel.text = "引擎错误"
        finishTyping()
        textLabel.text = msg
        toast(msg)
    }

    // MARK: - UITableView (chapter list)

    func numberOfSections(in tableView: UITableView) -> Int { 1 }

    func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
        sceneRows.count
    }

    func tableView(_ tableView: UITableView,
                   cellForRowAt indexPath: IndexPath) -> UITableViewCell {
        let cell = tableView.dequeueReusableCell(withIdentifier: "sceneCell", for: indexPath)
        let row = sceneRows[indexPath.row]
        let title = (row["title"] as? String) ?? ""
        let storage = (row["storage"] as? String) ?? ""
        let target = (row["target"] as? String) ?? ""
        let count = (row["textCount"] as? Int) ?? 0
        cell.backgroundColor = .clear
        cell.textLabel?.numberOfLines = 2
        cell.textLabel?.textColor = .white
        cell.textLabel?.font = .systemFont(ofSize: 14, weight: .medium)
        let head = title.isEmpty ? storage : title
        cell.textLabel?.text = "\(head)\n\(storage)  \(target)  ·  \(count) 句"
        return cell
    }

    func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
        tableView.deselectRow(at: indexPath, animated: true)
        let row = sceneRows[indexPath.row]
        let path = (row["archivePath"] as? String) ?? ""
        let target = (row["target"] as? String) ?? ""
        guard !path.isEmpty else { return }
        scenePanel.isHidden = true
        guard GBEngineBridge.loadScn(atPath: path, startLabel: target, lang: GalBoxSettings.langIndex) else {
            showError("场景载入失败：\(GBEngineBridge.lastError())")
            return
        }
        let title = (row["title"] as? String) ?? ""
        toast(title.isEmpty ? "已跳转" : "已跳转：\(title)")
        render(GBEngineBridge.currentStep())
    }
}

/// Pulls mixed 48 kHz stereo PCM from the C++ mixer and plays it.
///
/// The engine decodes Ogg Opus and Ogg Vorbis itself (see native/Engine/Audio),
/// so all this class does is own an AVAudioEngine and feed it a source node
/// that calls back into `AudioSystem::render`. Keeping the codec work on the
/// C++ side is what lets the audio be verified on Windows against ffmpeg
/// references instead of only on device.
///
/// Lives in this file on purpose: the Xcode project lists its sources
/// explicitly, and a new file would mean editing project.pbxproj for a class
/// that is 120 lines and belongs to this screen.
final class GameAudioOutput {

    private let engine = AVAudioEngine()
    private var source: AVAudioSourceNode?
    private var scratch: UnsafeMutablePointer<Float>?
    private let maxFrames = 8192
    private(set) var lastError: String?
    private(set) var running = false

    deinit {
        stop()
        // Deliberately *not* deallocating `scratch`: the render block may still
        // be in flight on the realtime thread for a few frames after stop(),
        // and a use-after-free there is a crash, while leaking 64 KB once when
        // this screen goes away costs nothing (the process owns it anyway).
    }

    /// Starts playback. Safe to call more than once; the second call is a no-op
    /// while the engine is already running.
    func start() {
        guard !running else { return }
        let session = AVAudioSession.sharedInstance()
        do {
            // .playback keeps game audio audible even with the ring/silent
            // switch on — a galgame with silent BGM reads as a broken port.
            try session.setCategory(.playback, mode: .default, options: [])
            try session.setActive(true)
        } catch {
            lastError = "AVAudioSession 设置失败: \(error.localizedDescription)"
        }

        if scratch == nil {
            let p = UnsafeMutablePointer<Float>.allocate(capacity: maxFrames * 2)
            p.initialize(repeating: 0, count: maxFrames * 2)
            scratch = p
        }
        guard let scratch else { return }
        guard let format = AVAudioFormat(commonFormat: .pcmFormatFloat32,
                                         sampleRate: Double(48000),
                                         channels: 2,
                                         interleaved: false) else {
            lastError = "无法创建 48 kHz 立体声格式"
            return
        }

        // Careful with the render block: it runs on a realtime thread and must
        // never allocate, lock a Swift object or touch UIKit. Only the scratch
        // buffer and the C++ mixer (which has its own short lock) are touched.
        let node = AVAudioSourceNode(format: format) { isSilence, _, frameCount, ablPtr in
            let wanted = min(Int(frameCount), 8192)
            let got = Int(GBEngineBridge.renderAudio(into: scratch, frames: wanted))
            isSilence.pointee = ObjCBool(got <= 0)
            let abl = UnsafeMutableAudioBufferListPointer(ablPtr)
            let n = max(got, 0)
            if abl.count >= 2 {
                for ch in 0..<2 {
                    guard let dst = abl[ch].mData?.assumingMemoryBound(to: Float.self) else { continue }
                    if n > 0 {
                        for i in 0..<n { dst[i] = scratch[i * 2 + ch] }
                    }
                    if n < wanted {
                        for i in n..<wanted { dst[i] = 0 }
                    }
                }
            } else if let dst = abl.first?.mData?.assumingMemoryBound(to: Float.self) {
                // Interleaved fallback (some routes hand back one buffer).
                let total = wanted * 2
                for i in 0..<min(n * 2, total) { dst[i] = scratch[i] }
                if n * 2 < total {
                    for i in (n * 2)..<total { dst[i] = 0 }
                }
            }
            return noErr
        }

        engine.attach(node)
        engine.connect(node, to: engine.mainMixerNode, format: format)
        engine.mainMixerNode.outputVolume = 1.0
        do {
            try engine.start()
            source = node
            running = true
            lastError = nil
        } catch {
            lastError = "AVAudioEngine 启动失败: \(error.localizedDescription)"
            engine.detach(node)
        }
    }

    func stop() {
        guard running || source != nil else { return }
        engine.stop()
        if let source {
            engine.detach(source)
            self.source = nil
        }
        running = false
        try? AVAudioSession.sharedInstance().setActive(false,
                                                        options: .notifyOthersOnDeactivation)
    }

    /// Called when a phone call or another app interrupts playback; without
    /// this the game stays silent after the call ends.
    func handleInterruption(_ began: Bool) {
        if began {
            engine.pause()
        } else if running {
            do { try engine.start() } catch {
                lastError = "音频恢复失败: \(error.localizedDescription)"
            }
        }
    }
}

