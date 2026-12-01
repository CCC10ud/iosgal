// visual_scene_test.swift — M1b 的渲染数据面判据（macOS 上直接跑，不碰 UIKit）
//
// VisualScene.swift 只做解析与几何，所以它能脱离 iOS 在 CI 上真跑：
//   swiftc VisualScene.swift visual_scene_test.swift -o vis_test && ./vis_test
//
// 测的是「宿主 JSON → 屏幕上会画在哪儿」这段纯逻辑：父链累加、叠放顺序、
// alpha、隐藏层保留、letterbox 缩放、坏 JSON 必须解析失败。
//
// 注意：swiftc 只在 main.swift 里允许顶层语句，本文件用 @main 包一层。
import Foundation
import CoreGraphics

@main
struct VisualSceneTest {
    static func main() {
        let failures = run()
        if failures > 0 {
            print("M1B_SWIFT_RESULT=ERR")
            exit(3)
        }
        print("M1B_SWIFT_RESULT=OK")
    }

    static func run() -> Int {
        var failures = 0
        func check(_ ok: Bool, _ what: String) {
            if ok {
                print("[m1b-swift] PASS \(what)")
            } else {
                print("[m1b-swift] FAIL \(what)")
                failures += 1
            }
        }

        // 与 m1v 演示脚本同形状的快照：bg(全屏) → box(父=bg, 160,120,960,480，含字)
        // → foot(根层, 620 处，opacity 200)。另加一个 hidden 层（数据面必须保留它）。
        let sample = """
        {"window":{"width":1280.00,"height":720.00,"visible":true},"droppedOps":0,
         "layers":[
          {"id":1,"parent":-1,"left":0.00,"top":0.00,"width":1280.00,"height":720.00,"opacity":255,"visible":true,"seq":1,
           "image":{"w":2,"h":2,"rev":1,"storage":"bg/room.png","rgba":"/wAA/wD/AP8AAP///////w=="},
           "ops":[{"kind":"fillRect","x":0.00,"y":0.00,"w":1280.00,"h":720.00,"color":1058848,"opacity":255}]},
          {"id":2,"parent":1,"left":160.00,"top":120.00,"width":960.00,"height":480.00,"opacity":255,"visible":true,"seq":2,
           "ops":[{"kind":"fillRect","x":0.00,"y":0.00,"w":960.00,"h":480.00,"color":2773098,"opacity":255},
                  {"kind":"drawText","x":40.00,"y":40.00,"color":16777215,"text":"GalBox M1b 场景图"}]},
          {"id":3,"parent":-1,"left":0.00,"top":620.00,"width":1280.00,"height":100.00,"opacity":200,"visible":true,"seq":3,
           "ops":[{"kind":"fillRect","x":0.00,"y":0.00,"w":1280.00,"h":100.00,"color":0,"opacity":255}]},
          {"id":4,"parent":2,"left":10.00,"top":10.00,"width":100.00,"height":50.00,"opacity":255,"visible":false,"seq":4,
           "ops":[]}
         ]}
        """

        // ---- 1) 解析 -------------------------------------------------
        guard let scene = VisualScene.decode(sample) else {
            print("[m1b-swift] FAIL decode returned nil")
            return failures + 1
        }
        check(scene.layers.count == 4, "解析出 4 个图层")
        check(scene.window.width == 1280 && scene.window.height == 720, "窗口尺寸 1280×720")
        check(scene.droppedOps == 0, "droppedOps 解析")

        // ---- 2) 叠放顺序 ---------------------------------------------
        check(scene.orderedLayers.map { $0.id } == [1, 2, 3, 4], "按 seq 叠放（后建在上）")

        // ---- 3) 父链累加 ---------------------------------------------
        let byId = Dictionary(uniqueKeysWithValues: scene.layers.map { ($0.id, $0) })
        let box = byId[2]!
        let hidden = byId[4]!
        check(scene.frame(for: byId[1]!) == CGRect(x: 0, y: 0, width: 1280, height: 720),
              "根层绝对 frame")
        check(scene.frame(for: box) == CGRect(x: 160, y: 120, width: 960, height: 480),
              "子层 frame = 父原点 + 自身 left/top")
        check(scene.frame(for: hidden) == CGRect(x: 170, y: 130, width: 100, height: 50),
              "两层嵌套的 frame 累加正确（bg 0 + box 160+10）")
        check(scene.absoluteOrigin(for: box) == .zero, "父在原点时子层原点是 0")

        // ---- 4) 隐藏层与 alpha ---------------------------------------
        check(hidden.visible == false, "隐藏层保留在数据里（只是 visible=false）")
        check(abs(byId[3]!.alpha - 200.0 / 255.0) < 0.001, "opacity 200 → alpha 0.784")

        // ---- 5) 指令 -------------------------------------------------
        check(box.safeOps.count == 2, "box 两条指令")
        check(box.safeOps[1].kind == .drawText, "第二条是 drawText")
        check(box.safeOps[1].text == "GalBox M1b 场景图", "文字正文")
        check(box.safeOps[1].color == 0xFFFFFF, "文字颜色")
        check(box.safeOps[0].rect == CGRect(x: 0, y: 0, width: 960, height: 480), "fillRect 矩形")
        check(box.safeOps[1].rect.width == 0, "drawText 没有 w/h，按 0 处理")

        // ---- 6) letterbox 缩放 ---------------------------------------
        check(abs(scene.aspectFitScale(in: CGSize(width: 640, height: 720)) - 0.5) < 0.0001,
              "宽受限时取宽比（640/1280 = 0.5）")
        check(abs(scene.aspectFitScale(in: CGSize(width: 1280, height: 360)) - 0.5) < 0.0001,
              "高受限时取高比（360/720 = 0.5）")
        check(scene.aspectFitScale(in: .zero) == 1, "容器为空时退回 1，不产生 NaN")

        // ---- 6.5) M3f：位图 -------------------------------------------
        let bgLayer = byId[1]!
        check(bgLayer.image != nil, "图层带 image 字段")
        check(bgLayer.image?.w == 2 && bgLayer.image?.h == 2, "图像尺寸 2×2")
        check(bgLayer.image?.storage == "bg/room.png", "图像 storage 原名")
        check(bgLayer.image?.pixelCount == 16, "像素数 = w*h*4")
        check(bgLayer.image?.rev == 1, "换图版本号 rev 解析")
        let pixels = bgLayer.image?.pixels
        check(pixels?.count == 16, "base64 解出 16 字节 RGBA")
        if let px = pixels {
            check(px[0] == 255 && px[1] == 0 && px[2] == 0 && px[3] == 255, "首像素 = 不透明红")
            check(px[12] == 255 && px[13] == 255 && px[14] == 255 && px[15] == 255, "末像素 = 不透明白")
        }
        // M3k：增量快照只带 rev，不带 base64 —— 数据面必须能解出来，
        // 且 pixels 为 nil（交给上层缓存复用）。
        let omitted = VisualLayerImage(w: 2, h: 2, storage: "bg/room.png",
                                       rgba: "", rev: 1, rgbaOmitted: true)
        check(omitted.rgbaOmitted == true, "增量快照标记 rgbaOmitted")
        check(omitted.pixels == nil, "省略像素时 pixels 为 nil（走缓存）")
        check(omitted.rev == 1, "增量快照仍带 rev")

        // 半截数据必须被判废，不能画出一张错位的图
        let broken = VisualLayerImage(w: 2, h: 2, storage: nil, rgba: "AAAA")
        check(broken.pixels == nil, "长度不符的 base64 返回 nil")

        // ---- 7) 坏输入 -----------------------------------------------
        check(VisualScene.decode("not json") == nil, "坏 JSON 解析失败而不是崩")
        check(VisualScene.decode("{\"window\":{\"width\":1280,\"height\":720,\"visible\":true}}") == nil,
              "缺 layers 字段解析失败")

        return failures
    }
}
