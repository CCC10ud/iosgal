import UIKit

/// Player-facing preferences. Values live in UserDefaults under keys the game
/// screen already reads, so a change takes effect on the next line without
/// tearing down the session.
enum GalBoxSettings {
    static let typeSpeed = "GalBoxTypeSpeed"      // seconds per character
    static let fontSize = "GalBoxFontSize"        // points
    static let autoDelay = "GalBoxAutoDelay"      // seconds per line in AUTO
    static let language = "GalBoxLangIndex"       // 0 ja / 1 en / 2 zh-Hans / 3 zh-Hant
    static let volume = "GalBoxVolume"            // 0..1 master

    static func registerDefaults() {
        UserDefaults.standard.register(defaults: [
            typeSpeed: 0.028,
            fontSize: 17.0,
            autoDelay: 2.0,
            language: 2,
            volume: 1.0
        ])
    }

    static var langIndex: Int { UserDefaults.standard.integer(forKey: language) }
}

final class SettingsViewController: UIViewController {

    /// Called after any change so the game can apply it to the live UI.
    var onChange: (() -> Void)?

    private let stack = UIStackView()

    override func viewDidLoad() {
        super.viewDidLoad()
        title = "设置"
        view.backgroundColor = UIColor(red: 0.07, green: 0.08, blue: 0.12, alpha: 1)

        stack.axis = .vertical
        stack.spacing = 18
        stack.translatesAutoresizingMaskIntoConstraints = false
        view.addSubview(stack)
        NSLayoutConstraint.activate([
            stack.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor, constant: 20),
            stack.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor, constant: -20),
            stack.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor, constant: 18)
        ])

        let d = UserDefaults.standard
        addSlider(title: "打字速度", detail: "越小越快；0.028 秒/字是默认",
                  min: 0.008, max: 0.10, step: 0.002,
                  value: d.double(forKey: GalBoxSettings.typeSpeed), format: "%.3f 秒/字") {
            d.set($0, forKey: GalBoxSettings.typeSpeed)
        }

        addSlider(title: "正文字号", detail: "对话框里的文字大小",
                  min: 14, max: 26, step: 1,
                  value: d.double(forKey: GalBoxSettings.fontSize), format: "%.0f pt") {
            d.set($0, forKey: GalBoxSettings.fontSize)
        }

        addSlider(title: "主音量", detail: "BGM / 语音 / 音效的总音量",
                  min: 0, max: 1, step: 0.02,
                  value: d.double(forKey: GalBoxSettings.volume), format: "", percent: true) {
            d.set($0, forKey: GalBoxSettings.volume)
            GBEngineBridge.setMasterVolume($0)
        }

        addSlider(title: "AUTO 间隔", detail: "自动播放时每句停留的时长",
                  min: 1.0, max: 6.0, step: 0.5,
                  value: d.double(forKey: GalBoxSettings.autoDelay), format: "%.1f 秒/句") {
            d.set($0, forKey: GalBoxSettings.autoDelay)
        }

        addLanguage()
        addScenePreview()

        let note = UILabel()
        note.text = "语言切换会在下一次进入章节时生效；当前剧本已载入的对白不会就地重排。"
        note.numberOfLines = 0
        note.textColor = .secondaryLabel
        note.font = .systemFont(ofSize: 12)
        stack.addArrangedSubview(note)

        navigationItem.rightBarButtonItem = UIBarButtonItem(
            barButtonSystemItem: .done, target: self, action: #selector(dismissSelf))
    }

    private func addSlider(title: String, detail: String, min: Double, max: Double,
                           step: Double, value: Double, format: String,
                           percent: Bool = false,
                           apply: @escaping (Double) -> Void) {
        let display: (Double) -> String = { percent ? String(format: "%.0f%%", $0 * 100)
                                                    : String(format: format, $0) }
        let box = UIStackView()
        box.axis = .vertical
        box.spacing = 4

        let head = UIStackView()
        head.axis = .horizontal
        let name = UILabel()
        name.text = title
        name.textColor = .white
        name.font = .systemFont(ofSize: 15, weight: .semibold)
        let valueLabel = UILabel()
        valueLabel.textColor = UIColor(red: 0.55, green: 0.8, blue: 1, alpha: 1)
        valueLabel.font = .monospacedDigitSystemFont(ofSize: 13, weight: .regular)
        valueLabel.textAlignment = .right
        valueLabel.text = display(value)
        head.addArrangedSubview(name)
        head.addArrangedSubview(valueLabel)
        box.addArrangedSubview(head)

        let sub = UILabel()
        sub.text = detail
        sub.textColor = .secondaryLabel
        sub.font = .systemFont(ofSize: 12)
        box.addArrangedSubview(sub)

        let slider = UISlider()
        slider.minimumValue = Float(min)
        slider.maximumValue = Float(max)
        slider.value = Float(value)
        // Snap to the step so 0.028 stays 0.028 instead of drifting to 0.0279.
        slider.addAction(UIAction { _ in
            let raw = Double(slider.value)
            let snapped = Swift.min(max, Swift.max(min, (raw / step).rounded() * step))
            slider.value = Float(snapped)
            valueLabel.text = display(snapped)
            apply(snapped)
            self.onChange?()
        }, for: .valueChanged)
        box.addArrangedSubview(slider)

        stack.addArrangedSubview(box)
    }

    private func addLanguage() {
        let box = UIStackView()
        box.axis = .vertical
        box.spacing = 6

        let name = UILabel()
        name.text = "对白语言"
        name.textColor = .white
        name.font = .systemFont(ofSize: 15, weight: .semibold)
        box.addArrangedSubview(name)

        let seg = UISegmentedControl(items: ["日文", "英文", "简中", "繁中"])
        seg.selectedSegmentIndex = min(3, max(0, UserDefaults.standard.integer(forKey: GalBoxSettings.language)))
        seg.addAction(UIAction { _ in
            UserDefaults.standard.set(seg.selectedSegmentIndex, forKey: GalBoxSettings.language)
            self.onChange?()
        }, for: .valueChanged)
        box.addArrangedSubview(seg)

        stack.addArrangedSubview(box)
    }

    /// M1b：把 TJS2 宿主的场景图铺到屏幕上。放在设置里当诊断入口——
    /// 它还不是「游戏画面」，而是渲染链的肉眼验收口。
    private func addScenePreview() {
        let box = UIStackView()
        box.axis = .vertical
        box.spacing = 4

        let button = UIButton(type: .system)
        button.setTitle("场景图预览（M1b）", for: .normal)
        button.contentHorizontalAlignment = .left
        button.titleLabel?.font = .systemFont(ofSize: 15, weight: .semibold)
        button.addAction(UIAction { [weak self] _ in
            let vc = VisualSceneViewController()
            let nav = UINavigationController(rootViewController: vc)
            nav.modalPresentationStyle = .fullScreen
            self?.present(nav, animated: true)
        }, for: .touchUpInside)
        box.addArrangedSubview(button)

        let sub = UILabel()
        sub.text = "执行内置演示脚本，显示窗口/图层/填色/文字的渲染结果"
        sub.textColor = .secondaryLabel
        sub.font = .systemFont(ofSize: 12)
        box.addArrangedSubview(sub)

        stack.addArrangedSubview(box)
    }

    @objc private func dismissSelf() {
        dismiss(animated: true)
    }
}
