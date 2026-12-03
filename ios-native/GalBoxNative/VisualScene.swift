// VisualScene.swift — M1b：宿主场景图的纯数据模型（不依赖 UIKit）
//
// 数据来源是 native/Host/HostBridge.cpp 的 GalBoxTJS2VisualSnapshot()：
//   {"window":{width,height,visible},"droppedOps":N,
//    "layers":[{id,parent,left,top,width,height,opacity,visible,seq,
//               ops:[{kind:"fillRect",x,y,w,h,color,opacity}
//                     {kind:"drawText",x,y,color,text}]}]}
//
// 这一层刻意**只做几何解析**：图层坐标是相对父层的，平台要按父链累加成
// 绝对坐标；叠放顺序按 seq。它不引入 UIKit，所以 CI 可以在 macOS 上用
// swiftc 直接跑判据（UIKit 渲染在 VisualSceneView.swift，只能编译不能跑）。
import Foundation
import CoreGraphics

struct VisualOp: Decodable {
    enum Kind: String, Decodable {
        case fillRect
        case drawText
    }

    let kind: Kind
    let x: Double
    let y: Double
    /// fillRect 才有；drawText 的尺寸由字体决定。
    let w: Double?
    let h: Double?
    /// 0xRRGGBB
    let color: Int
    /// fillRect 才有；drawText 的透明度由图层 alpha 决定。
    let opacity: Int?
    let text: String?
    /// M4q：drawText 的字号（像素）。KAG 侧 Font.height 原值，0/缺省 = 未给。
    let size: Double?

    var rect: CGRect {
        CGRect(x: x, y: y, width: w ?? 0, height: h ?? 0)
    }

    var alpha: CGFloat {
        CGFloat(min(255, max(0, opacity ?? 255))) / 255
    }
}

/// M3f：宿主解好的图像（RGBA8888 + base64）。宿主不做 PNG 重编码，
/// 直接把像素发过来；这一层只负责「base64 → 连续 RGBA 字节」，
/// 不引 UIKit，所以仍能在 macOS 的 swiftc 判据里真跑。
struct VisualLayerImage: Decodable {
    let w: Int
    let h: Int
    /// 原始 storage 名（诊断 / 去重用）。
    let storage: String?
    /// w*h*4 字节 RGBA8888 的 base64。
    let rgba: String
    /// M3g：宿主换图版本号。同 rev = 同一张图，平台可复用已建好的纹理。
    let rev: Int?
    /// M3k：宿主判定「这张图上次已发过」，本次不带 base64。
    let rgbaOmitted: Bool?
    /// M4k：pimg 图层 —— 宿主直接把容器里的 RIFF/WEBP 块透传过来，
    /// 由平台侧 ImageIO 解码（iOS 14+ 原生支持 WebP，无需 libwebp）。
    let webp: String?
    /// M4k：块在 pimg 里的序号（诊断用）。
    let block: Int?

    init(w: Int, h: Int, storage: String?, rgba: String, rev: Int? = nil,
         rgbaOmitted: Bool? = nil, webp: String? = nil, block: Int? = nil) {
        self.w = w
        self.h = h
        self.storage = storage
        self.rgba = rgba
        self.rev = rev
        self.rgbaOmitted = rgbaOmitted
        self.webp = webp
        self.block = block
    }

    /// M4k：WebP 块的原始字节；为空说明这一层不是 pimg 来源。
    var webpData: Data? {
        guard let webp, !webp.isEmpty,
              let data = Data(base64Encoded: webp), data.count > 12 else { return nil }
        return data
    }

    var pixelCount: Int { max(0, w) * max(0, h) * 4 }

    /// base64 解出来的字节；长度不符就返回 nil（半截数据宁可不画）。
    var pixels: Data? {
        if rgbaOmitted == true { return nil }   // M3k：本次没带像素，交给缓存
        guard w > 0, h > 0, let data = Data(base64Encoded: rgba) else { return nil }
        guard data.count == pixelCount else { return nil }
        return data
    }

    var size: CGSize { CGSize(width: max(0, w), height: max(0, h)) }
}

struct VisualLayer: Decodable {
    let id: Int
    /// -1 = 直接挂在窗口根上。
    let parent: Int
    let left: Double
    let top: Double
    let width: Double
    let height: Double
    let opacity: Int
    let visible: Bool
    let seq: Int
    let ops: [VisualOp]
    /// M3f：本层的位图（bg / 立绘）。缺省 = 这层没有图。
    let image: VisualLayerImage?
    /// 图太大被宿主挡掉的标记（只用于诊断，不参与绘制）。
    let imageTooLarge: Bool?

    var size: CGSize { CGSize(width: width, height: height) }
    var alpha: CGFloat { CGFloat(min(255, max(0, opacity))) / 255 }
    /// 单层指令上限（与宿主一致）。宿主已经截断，这里再做一次防御。
    var safeOps: [VisualOp] { Array(ops.prefix(64)) }
}

struct VisualSceneWindow: Decodable {
    let width: Double
    let height: Double
    let visible: Bool
    var size: CGSize { CGSize(width: width, height: height) }
}

struct VisualScene: Decodable {
    let window: VisualSceneWindow
    let droppedOps: Int
    let layers: [VisualLayer]

    static func decode(_ json: String) -> VisualScene? {
        guard let data = json.data(using: .utf8) else { return nil }
        return try? JSONDecoder().decode(VisualScene.self, from: data)
    }

    /// 叠放顺序：后建的在上面。
    var orderedLayers: [VisualLayer] {
        layers.sorted { $0.seq < $1.seq }
    }

    /// 父层累积出的绝对原点。parent = -1 或父层不存在时归零（并限深度防环）。
    func absoluteOrigin(for layer: VisualLayer) -> CGPoint {
        var lookup: [Int: VisualLayer] = [:]
        for l in layers { lookup[l.id] = l }

        var origin = CGPoint.zero
        var current = layer.parent
        var depth = 0
        while current >= 0, depth < 32 {
            guard let p = lookup[current] else { break }
            origin.x += CGFloat(p.left)
            origin.y += CGFloat(p.top)
            current = p.parent
            depth += 1
        }
        return origin
    }

    /// 图层在窗口坐标系里的绝对矩形（父链原点 + 自身 left/top）。
    func frame(for layer: VisualLayer) -> CGRect {
        let origin = absoluteOrigin(for: layer)
        return CGRect(x: origin.x + CGFloat(layer.left),
                      y: origin.y + CGFloat(layer.top),
                      width: CGFloat(max(0, layer.width)),
                      height: CGFloat(max(0, layer.height)))
    }

    /// 把 1280×720 的舞台等比塞进容器（letterbox）。
    func aspectFitScale(in container: CGSize) -> CGFloat {
        guard window.width > 0, window.height > 0 else { return 1 }
        if container.width <= 0 || container.height <= 0 { return 1 }
        return min(container.width / CGFloat(window.width),
                   container.height / CGFloat(window.height))
    }
}
