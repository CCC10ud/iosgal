// VisualSceneViewController.swift — M1b 场景图预览页
//
// 目的：让「宿主场景图 → 屏幕」这条链在**没有可玩流程**之前也能被真数据驱动。
// 页面自己触发 M1b 演示脚本（不依赖 KAG 骨架、不依赖游戏进度），拿到快照后
// 交给 VisualSceneView 铺成视图树；另外提供「刷新」按钮重新拉当前场景。
import UIKit

final class VisualSceneViewController: UIViewController {

    /// M4a：同一个页面两种用法。
    ///  · false（默认）= M1b 场景图预览：跑纯 TJS 演示脚本，只看渲染对不对。
    ///  · true = **KAG 真跑播放页**：跑官方 startup.tjs → Initialize.tjs →
    ///    kag.process("first.ks")，保留引擎，点击走 `tjs2AdvanceTap()`。
    /// 不新开文件而做模式开关，是因为 iOS 侧改文件必须手改 project.pbxproj，
    /// 而没有 macOS runner 时新 Swift 文件无法本地编译验证 —— 少一处登记就少一次翻车。
    var playsKAG: Bool = false

    /// 真跑模式要打开的游戏包（.xp3 / 目录）。空串表示沿用上一次打开的包
    /// （场景图预览页的老用法）。
    var packagePath: String = ""

    private let sceneView = VisualSceneView()
    /// 引擎自己混音（BGM / 语音 / SE），这里只负责把 PCM 拉到扬声器。
    /// 真跑页以前完全没有音频对象 —— 屏幕上出字、耳朵里没声音。
    private let audioOut = GameAudioOutput()
    private let status = UILabel()

    // M38：自动模式。引擎侧按 1.2 秒闸门决定「这一拍要不要真的推进」，
    // 这里只负责按帧喂 —— 不点屏幕也能往下走，但绝不冒充玩家点击。
    private var autoTimer: Timer?
    /// 真跑模式的画面刷新（只重画，不推进）。
    private var refreshTimer: Timer?
    private var refreshBusy = false
    private var autoOn = false
    private var autoBusy = false
    // M74：最近一次运行期失败的完整正文。status 只有一行、12pt 灰字，
    // 真跑起来卡住时玩家根本看不到重点；这里留住原文，点状态栏弹全文。
    private var lastFailureDetail = ""

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "场景图预览"
        view.backgroundColor = UIColor(red: 0.07, green: 0.08, blue: 0.12, alpha: 1)

        sceneView.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(sceneView)

        status.numberOfLines = 0
        status.textColor = UIColor(white: 1, alpha: 0.7)
        status.font = .systemFont(ofSize: 12)
        status.translatesAutoresizingMaskIntoConstraints = false
        status.isUserInteractionEnabled = true
        status.addGestureRecognizer(UITapGestureRecognizer(target: self,
                                                          action: #selector(showFailureDetail)))
        view.addSubview(status)

        NSLayoutConstraint.activate([
            sceneView.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 12),
            sceneView.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -12),
            sceneView.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor, constant: 12),
            sceneView.bottomAnchor.constraint(equalTo: status.topAnchor, constant: -8),
            status.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 16),
            status.trailingAnchor.constraint(equalTo: view.trailingAnchor, constant: -16),
            status.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor, constant: -12),
            status.heightAnchor.constraint(greaterThanOrEqualToConstant: 32)
        ])

        navigationItem.rightBarButtonItems = [
            UIBarButtonItem(title: "刷新", style: .plain, target: self, action: #selector(loadDemo)),
            UIBarButtonItem(barButtonSystemItem: .done, target: self, action: #selector(dismissSelf))
        ]
        if playsKAG {
            // 从列表点进来时 title 就是游戏名，别用调试页的名字盖掉它。
            let incoming = title ?? ""
            title = incoming.isEmpty ? "运行游戏" : incoming
            navigationItem.rightBarButtonItems = [
                UIBarButtonItem(title: "自动", style: .plain,
                                target: self, action: #selector(onAutoToggle)),
                UIBarButtonItem(barButtonSystemItem: .done, target: self,
                                action: #selector(dismissSelf))
            ]
            let tap = UITapGestureRecognizer(target: self, action: #selector(onPlayTap(_:)))
            sceneView.addGestureRecognizer(tap)
            sceneView.isUserInteractionEnabled = true
            audioOut.start()
            if let err = audioOut.lastError { toastLine(err) }
            if packagePath.isEmpty {
                startKAG()
            } else {
                // 先打开包，再执行包自己的 startup.tjs —— 顺序错了引擎会读
                // 上一次的包（或什么都没有），启动链在第一句就断。
                let path = packagePath
                let title = self.title
                DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                    let opened = GBEngineBridge.openPackage(atPath: path)
                    let err = opened ? "" : GBEngineBridge.lastError()
                    DispatchQueue.main.async {
                        guard let self else { return }
                        if !opened {
                            self.showFailure("游戏包打不开", detail: err, prefix: "打开")
                            return
                        }
                        self.title = title
                        self.startKAG()
                    }
                }
            }
            // 引擎自己会做换场/淡入淡出，画面靠定时快照刷新；点击只负责推进。
            refreshTimer = Timer.scheduledTimer(withTimeInterval: 0.45, repeats: true) { [weak self] _ in
                self?.refreshFrame()
            }
        } else {
            loadDemo()
        }
    }

    // MARK: - KAG playback (M4a)

    /// 启动官方播放链路，并把引擎保活 —— 之后每次点击都在同一个引擎上推进。
    /// startup.tjs 会递归加载 Initialize.tjs 与 KAG 系统脚本，必须后台跑。
    private func startKAG() {
        status.text = "正在启动 KAG 播放链路…"
        GBEngineBridge.tjs2SetRetainEngine(true)
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let result = GBEngineBridge.tjs2ExecStartup()
            DispatchQueue.main.async { self?.applyKAG(result, prefix: "启动") }
        }
    }

    @objc private func onPlayTap(_ g: UITapGestureRecognizer) {
        // 先把视图坐标还原成舞台坐标：引擎自己的命中判定用的是 1920x1440
        // 那套坐标，标题按钮 / 选项 / 菜单都靠它。坐标算不出来时才退回到
        // 「无坐标推进」（只够推进对白）。
        let viewPoint = g.location(in: sceneView)
        let enginePoint = sceneView.enginePoint(from: viewPoint)
        // 点击也要放后台：一次推进包含 timerCallback 与场景图重算。
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            if let p = enginePoint, GBEngineBridge.tjs2Tap(x: Double(p.x), y: Double(p.y)) {
                // TapAt 内部已经推进过一拍，这里只要重画。
                let snapshot = GBEngineBridge.visualSnapshotJSON()
                DispatchQueue.main.async {
                    guard let self else { return }
                    if let scene = snapshot.flatMap(VisualScene.decode) {
                        let count = self.sceneView.load(scene)
                        self.status.isHidden = true
                    }
                }
                return
            }
            let tap = GBEngineBridge.tjs2AdvanceTap()
            let snapshot = GBEngineBridge.visualSnapshotJSON()
            DispatchQueue.main.async {
                guard let self else { return }
                if let scene = snapshot.flatMap(VisualScene.decode) {
                    let count = self.sceneView.load(scene)
                    let tapText = (tap?["tap"] as? String) ?? "?"
                    self.status.text = "\(count) 层 · \(tapText)"
                } else {
                    self.status.text = "场景图返回空（引擎可能已停止）"
                }
            }
        }
    }

    /// 只重画不推进：引擎的过渡、光标闪烁都在自己的 tick 里变，画面得跟上。
    private func refreshFrame() {
        guard refreshBusy == false else { return }
        refreshBusy = true
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let snapshot = GBEngineBridge.visualSnapshotJSON()
            DispatchQueue.main.async {
                guard let self else { return }
                self.refreshBusy = false
                guard let scene = snapshot.flatMap(VisualScene.decode) else { return }
                let count = self.sceneView.load(scene)
                if count > 0, self.status.text?.hasPrefix("⚠") != true {
                    self.status.isHidden = true
                }
            }
        }
    }

    /// 状态栏那行字的临时提示（音频起不来时用，不遮挡画面）。
    private func toastLine(_ text: String) {
        status.isHidden = false
        status.textColor = UIColor(red: 1, green: 0.72, blue: 0.35, alpha: 1)
        status.text = "⚠︎ " + text
    }

    override func viewWillDisappear(_ animated: Bool) {
        super.viewWillDisappear(animated)
        audioOut.stop()
        refreshTimer?.invalidate()
        refreshTimer = nil
        autoTimer?.invalidate()
        autoTimer = nil
        autoOn = false
        GBEngineBridge.tjs2SetRetainEngine(false)
    }

    @objc private func onAutoToggle() {
        autoOn.toggle()
        autoTimer?.invalidate()
        autoTimer = nil
        guard autoOn else {
            status.text = "自动：关"
            return
        }
        status.text = "自动：开（1.2 秒/句）"
        autoTimer = Timer.scheduledTimer(withTimeInterval: 0.12, repeats: true) { [weak self] _ in
            guard let self, self.autoOn, !self.autoBusy else { return }
            self.autoBusy = true
            DispatchQueue.global(qos: .userInitiated).async {
                _ = GBEngineBridge.tjs2AutoTick()
                let snapshot = GBEngineBridge.visualSnapshotJSON()
                DispatchQueue.main.async {
                    self.autoBusy = false
                    if let scene = snapshot.flatMap(VisualScene.decode) {
                        let count = self.sceneView.load(scene)
                        self.status.text = "自动 · \(count) 层"
                    }
                }
            }
        }
    }

    private func applyKAG(_ result: [String: Any], prefix: String) {
        // M74：运行期失败的三种来源，按「越具体越优先」取一条全文。
        // 以前这些只在 status 里截 60 字，玩家看到的是一句被切断的噪音。
        var detail = ""
        let block = (result["fatalBlock"] as? String) ?? ""
        let line = (result["fatalLine"] as? Int) ?? -1
        var why = (result["fatalException"] as? String) ?? ""
        if why.isEmpty { why = (result["fatal"] as? String) ?? "" }
        if why.isEmpty { why = (result["lastScriptError"] as? String) ?? "" }
        let reason = (result["reason"] as? String) ?? ""
        let diagnosticError = (result["error"] as? String) ?? ""
        if !why.isEmpty {
            detail = why
            if !block.isEmpty { detail += "\n\n位置：\(block):\(line)" }
        } else if !reason.isEmpty {
            detail = reason
        } else if !diagnosticError.isEmpty {
            detail = diagnosticError
        }
        // M51：优先显示人话（「这个游戏用到了我们还没实现的功能：X」）。
        var friendly = ""
        if let diag = result["diagnosis"] as? [String: Any],
           let f = diag["friendly"] as? String {
            friendly = f
        }

        if (result["ok"] as? Bool) != true {
            let shown = friendly.isEmpty ? (detail.isEmpty ? "未知" : detail) : friendly
            showFailure(shown, detail: detail.isEmpty ? shown : detail,
                        prefix: prefix)
            if let live = GBEngineBridge.visualSnapshotJSON(),
               let scene = VisualScene.decode(live) {
                _ = sceneView.load(scene)
            } else {
                _ = sceneView.load(nil)
            }
            return
        }

        if let live = GBEngineBridge.visualSnapshotJSON(),
           let scene = VisualScene.decode(live) {
            let count = sceneView.load(scene)
            if detail.isEmpty {
                clearFailure()
                status.text = "KAG \(prefix) · \(count) 层 · 点画面继续"
            } else {
                // 还能画，但脚本里已经抛过 —— 这最常见（一句坏标签不该让
                // 整个游戏停），所以只提示、不遮挡画面。
                showFailure("还有一层能画，但脚本报错：\(detail)", detail: detail,
                            prefix: prefix)
            }
        } else if (result["ok"] as? Bool) != true {
            _ = sceneView.load(nil)
        }
    }

    /// M74：把失败写得看得见。红色 + 加粗，最多 4 行，点一下看全文。
    private func showFailure(_ short: String, detail: String, prefix: String) {
        lastFailureDetail = "KAG \(prefix)\n\n\(detail)"
        status.textColor = UIColor(red: 1, green: 0.45, blue: 0.42, alpha: 1)
        status.font = .systemFont(ofSize: 13, weight: .semibold)
        // 底栏只有 4 行左右的余量，长报错在这里必须截断，全文进弹窗。
        let brief = short.count > 90 ? String(short.prefix(90)) + "…" : short
        status.text = "⚠︎ " + brief + "\n（点这里看完整报错）"
    }

    private func clearFailure() {
        if lastFailureDetail.isEmpty { return }
        lastFailureDetail = ""
        status.textColor = UIColor(white: 1, alpha: 0.7)
        status.font = .systemFont(ofSize: 12)
    }

    @objc private func showFailureDetail() {
        guard !lastFailureDetail.isEmpty else { return }
        let alert = UIAlertController(title: "运行期报错",
                                      message: lastFailureDetail,
                                      preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: "复制", style: .default) { _ in
            UIPasteboard.general.string = self.lastFailureDetail
        })
        alert.addAction(UIAlertAction(title: "关闭", style: .cancel))
        present(alert, animated: true)
    }

    @objc private func dismissSelf() {
        autoTimer?.invalidate(); autoTimer = nil; autoOn = false
        if playsKAG { GBEngineBridge.tjs2SetRetainEngine(false) }
        dismiss(animated: true)
    }

    /// 演示脚本是纯 TJS 调用（只碰 GalBoxVisual），毫秒级；为稳妥仍放后台，
    /// 避免以后脚本写长了卡主线程。
    @objc private func loadDemo() {
        status.text = "正在执行 M1b 演示脚本…"
        DispatchQueue.global(qos: .userInitiated).async {
            let result = GBEngineBridge.tjs2VisualDemo()
            DispatchQueue.main.async { [weak self] in
                self?.apply(result)
            }
        }
    }

    private func apply(_ result: [String: Any]) {
        guard (result["ok"] as? Bool) == true,
              let snapshot = result["snapshot"] as? String,
              let scene = VisualScene.decode(snapshot) else {
            // 演示接口失败时退一步读「当前场景」：可能是用户在游戏里跑过 startup，
            // 场景图里已有部分图层。
            if let live = GBEngineBridge.visualSnapshotJSON(),
               let scene = VisualScene.decode(live) {
                let count = sceneView.load(scene)
                status.text = "演示接口不可用，已显示当前场景：\(count) 层"
            } else {
                let reason = (result["reason"] as? String) ?? "场景图返回空"
                _ = sceneView.load(nil)
                status.text = reason
            }
            return
        }
        let count = sceneView.load(scene)
        var detail = "演示场景 \(count) 层 · 窗口 \(Int(scene.window.width))×\(Int(scene.window.height))"
        if scene.droppedOps > 0 { detail += " · 丢弃 \(scene.droppedOps)" }
        status.text = detail
    }
}
