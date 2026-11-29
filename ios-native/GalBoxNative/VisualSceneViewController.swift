// VisualSceneViewController.swift — M1b 场景图预览页
//
// 目的：让「宿主场景图 → 屏幕」这条链在**没有可玩流程**之前也能被真数据驱动。
// 页面自己触发 M1b 演示脚本（不依赖 KAG 骨架、不依赖游戏进度），拿到快照后
// 交给 VisualSceneView 铺成视图树；另外提供「刷新」按钮重新拉当前场景。
import UIKit

final class VisualSceneViewController: UIViewController {

    private let sceneView = VisualSceneView()
    private let status = UILabel()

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
        loadDemo()
    }

    @objc private func dismissSelf() { dismiss(animated: true) }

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
