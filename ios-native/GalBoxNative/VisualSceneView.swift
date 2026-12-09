// VisualSceneView.swift — M1b：把场景图铺成真正可上屏的视图树
//
// 输入只有 VisualScene（宿主 JSON 的解析结果），输出是一棵 UIView 树：
//   · 每个图层一个容器 UIView（绝对 frame、alpha、hidden、clipsToBounds）；
//   · fillRect → 容器里的实色 UIView（相对该层原点）；
//   · drawText → UILabel（文本 / 颜色 / 字号按图层高度取一个不失调的值）。
//
// 刻意**不复用**游戏自己的对话框渲染：那条链（.scn → Step）和 TJS2 场景图
// 是两条独立的数据源，混用会让 M5 的双模式对比失去基准。
import UIKit

final class VisualSceneView: UIView {

    private var scene: VisualScene?
    /// M3g：按图层 id 缓存已装配的 UIImage。宿主每帧都重发 base64，
    /// rev 不变就说明是同一张图，没必要再建一次 CGImage。
    private var imageCache: [Int: (rev: Int, image: UIImage)] = [:]
    private let stage = UIView()
    private let hint = UILabel()
    private var stageSize: CGSize = .zero

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .black
        stage.backgroundColor = UIColor(red: 0.06, green: 0.06, blue: 0.08, alpha: 1)
        stage.clipsToBounds = true
        addSubview(stage)

        hint.numberOfLines = 0
        hint.textColor = UIColor(white: 1, alpha: 0.55)
        hint.font = .systemFont(ofSize: 12)
        hint.textAlignment = .center
        addSubview(hint)
    }

    required init?(coder: NSCoder) { fatalError("init(coder:) has not been implemented") }

    @discardableResult
    func load(_ scene: VisualScene?) -> Int {
        self.scene = scene
        stage.subviews.forEach { $0.removeFromSuperview() }

        guard let scene else {
            stageSize = .zero
            hint.text = "没有场景数据（宿主未安装或演示脚本失败）"
            setNeedsLayout()
            return 0
        }

        stageSize = scene.window.size
        stage.frame = CGRect(origin: .zero, size: stageSize)
        stage.isHidden = !scene.window.visible

        var built = 0
        for layer in scene.orderedLayers {
            let container = UIView(frame: scene.frame(for: layer))
            container.clipsToBounds = true
            container.isHidden = !layer.visible
            container.alpha = layer.alpha
            container.backgroundColor = .clear

            // M3f：先铺本层位图（bg / 立绘），再叠 fillRect / drawText，
            // 与 KAG 的层内顺序一致（图是底的）。
            if let img = layer.image, let ui = Self.cachedImage(for: layer, image: img, cache: &imageCache) {
                let iv = UIImageView(frame: CGRect(origin: .zero, size: img.size))
                iv.image = ui
                iv.contentMode = .scaleToFill
                iv.isUserInteractionEnabled = false
                container.addSubview(iv)
            }

            for op in layer.safeOps {
                switch op.kind {
                case .fillRect:
                    let fill = UIView(frame: op.rect)
                    fill.backgroundColor = Self.color(op.color).withAlphaComponent(op.alpha)
                    fill.isUserInteractionEnabled = false
                    container.addSubview(fill)
                case .drawText:
                    // M4q：字号优先用宿主透传的 Font.height —— KAG 就是按这个
                    // 值算字宽和行高的，平台侧必须一致，否则每个 glyph 的位置
                    // 正确但字形大小是错的，一行 20+ 字会叠成一团。
                    let fs: CGFloat = (op.size ?? 0) > 0
                        ? CGFloat(op.size ?? 0) : Self.fontSize(for: layer)
                    let label = UILabel(frame: CGRect(x: op.x, y: op.y,
                                                      width: max(64, layer.width - op.x),
                                                      height: fs * 1.6))
                    label.text = op.text
                    label.textColor = Self.color(op.color)
                    label.font = .systemFont(ofSize: fs, weight: .semibold)
                    // KAG 已经把折行、对齐、每个 glyph 的 (x,y) 全算好了；
                    // UILabel 若再自动换行就是第二次折行 —— 排版会散。
                    label.numberOfLines = 1
                    label.lineBreakMode = .byClipping
                    label.isUserInteractionEnabled = false
                    container.addSubview(label)
                }
            }
            stage.addSubview(container)
            built += 1
        }

        var detail = "\(built) 层"
        if scene.droppedOps > 0 { detail += " · 丢弃指令 \(scene.droppedOps)" }
        hint.text = detail
        // 真运行时不把「N 层」这行字压在游戏画面上；只有拿不到场景数据时
        // 才用它说明原因（空场景的诊断比干净画面重要）。
        hint.isHidden = built > 0
        setNeedsLayout()
        return built
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        hint.frame = CGRect(x: 12, y: bounds.height - 26,
                            width: bounds.width - 24, height: 20)
        guard stageSize.width > 0, stageSize.height > 0, let scene else { return }
        let scale = scene.aspectFitScale(in: bounds.size)
        stage.transform = .identity
        stage.frame = CGRect(x: 0, y: 0, width: stageSize.width, height: stageSize.height)
        stage.transform = CGAffineTransform(scaleX: scale, y: scale)
        stage.center = CGPoint(x: bounds.midX, y: bounds.midY)
    }

    /// M3g：rev 命中就复用，否则重建并写回缓存。
    static func cachedImage(for layer: VisualLayer,
                            image: VisualLayerImage,
                            cache: inout [Int: (rev: Int, image: UIImage)]) -> UIImage? {
        let rev = image.rev ?? 0
        if let hit = cache[layer.id], hit.rev == rev { return hit.image }
        guard let built = Self.image(from: image) else { return nil }
        cache[layer.id] = (rev, built)
        return built
    }

    /// M3f：宿主发来的 RGBA8888（直通 alpha）→ UIImage。
    /// 用 CGContext 手工装配而不是 PNG 解码，省一次编解码。
    static func image(from layerImage: VisualLayerImage) -> UIImage? {
        // M4k：pimg 图层优先走 WebP。宿主只搬字节，解码交给 ImageIO；
        // 设备上万一不支持（iOS < 14）就自然落到下面的 RGBA 分支。
        if let webp = layerImage.webpData, let decoded = UIImage(data: webp) {
            return decoded
        }
        guard let data = layerImage.pixels, layerImage.w > 0, layerImage.h > 0 else { return nil }
        let w = layerImage.w, h = layerImage.h
        guard let provider = CGDataProvider(data: data as CFData) else { return nil }
        // kCGImageAlphaLast = 非预乘 alpha，正好对应解码器吐出的直通 RGBA。
        let bitmapInfo = CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue)
        guard let cg = CGImage(width: w, height: h, bitsPerComponent: 8,
                                bitsPerPixel: 32, bytesPerRow: w * 4,
                                space: CGColorSpaceCreateDeviceRGB(),
                                bitmapInfo: bitmapInfo,
                                provider: provider, decode: nil,
                                shouldInterpolate: false,
                                intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: cg)
    }

    /// 触摸点 → 游戏坐标。引擎自己的命中判定（标题按钮、选项、菜单）用的
    /// 是**舞台坐标**（scene.window.size，本作 1920x1440），所以这里必须把
    /// 视图坐标按 aspectFit 比例反算回去，不能把 UIKit 的点直接递进去。
    func enginePoint(from point: CGPoint) -> CGPoint? {
        guard stageSize.width > 0, stageSize.height > 0, let scene else { return nil }
        let scale = scene.aspectFitScale(in: bounds.size)
        guard scale > 0 else { return nil }
        // stage 被 transform 缩放了，center 在视图中心：先换成 stage 内坐标。
        let originX = stage.center.x - stageSize.width * scale / 2
        let originY = stage.center.y - stageSize.height * scale / 2
        return CGPoint(x: (point.x - originX) / scale, y: (point.y - originY) / scale)
    }

    /// 0xRRGGBB → UIColor
    static func color(_ rgb: Int) -> UIColor {
        let r = CGFloat((rgb >> 16) & 0xFF) / 255
        let g = CGFloat((rgb >> 8) & 0xFF) / 255
        let b = CGFloat(rgb & 0xFF) / 255
        return UIColor(red: r, green: g, blue: b, alpha: 1)
    }

    /// 字号跟图层高度走：KAG 的字号是「每行像素」，这里不引真字体度量，
    /// 先用高度的 1/14 做近似，保证演示场景看起来不失调。
    static func fontSize(for layer: VisualLayer) -> CGFloat {
        let raw = CGFloat(max(0, layer.height)) / 14
        return min(96, max(12, raw))
    }
}
