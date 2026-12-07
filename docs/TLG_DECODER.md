# TLG 解码器（M123）

galgame 资源站上流通的「模拟器版」包，立绘/背景/界面图几乎全是 `.tlg`
（Kirikiri 自有格式，原版由 `tvpgl` 原生解码）。iOS 上没有任何系统 API 认识
它，所以宿主必须自带一份解码器——这是「看得见」这条指标的前置条件。

## 支持范围

| 形态 | 说明 |
| --- | --- |
| `TLG6.0\0raw\x1a` | Golomb-Rice 熵编码 + 32 种行滤波，3/4/1 通道 |
| `TLG5.0\0raw\x1a` | LZSS(4096 环窗) + 逐行差分前缀和，3/4/1 通道 |
| `TLG0.0\0sds\x1a` | sds 容器，取第一个内嵌图层（立绘/背景都是单层） |
| `XXXYYY\0raw\x1a` / `XXXZZZ\0raw\x1a` / `JKMXE8\0raw\x1a` | 单字节 XOR 混淆变体（只翻转指定偏移的一字节） |
| `mark != 0` 的块 | TLG5 未压缩原始块（直接拷贝） |

输出统一为 RGBA8888，交给 `VisualScene` 直接贴图；`TLG` 的 alpha 原样保留
（消息框、立绘边缘都靠它）。

## 实现位置

- `native/Host/TlgDecoder.{h,cpp}`：纯解码，无 TJS/UIKit 依赖，可单测。
- `native/Host/HostBridge.cpp` 的图像装载分支：按魔数嗅探，先 TLG 后 PNG，
  RIFF/WEBP 仍走原来的透传路径。
- `tools/tlg_test.cpp`：开发期工具，解 `.tlg` → PNG，并可逐像素比对基准。

## 正确性怎么证明的

不靠"看着像"，而是**与参考实现逐字节比对**：

1. 取 Rust 版参考实现 `libtlg-rs 0.2.4`（MIT，`load_tlg.rs` / `tvpgl.rs` /
   `slide.rs` / `stream.rs`），按同样的语义移植。
2. 用参考实现真实解码官方 KAG3 demo 的 `messageframe.tlg`（600x176，
   TLG0 包 TLG6），与我们的输出逐像素比对 → **0 字节差异**。
3. 用参考实现（`save_tlg`，只支持 TLG5）把**已知原始像素**编码成
   `samples/tlg/*.tlg`（37x21 BGRA / 129x17 灰度 / 8x8 BGRA，都故意避开 8
   的整数倍），我们解出来再和原始像素比 → **0 字节差异**。
   这三个夹具进了回归，钉死「解码结果 == 编码前像素」。

回归入口在 `tools/build_tjs2_test.sh`（`M123 TLG 解码器逐像素比对`），
另有一个 `TLGIMG` 场景从脚本侧走 `Layer.loadImages`，验证
「脚本 → 解码 → 层记账 → 快照」整条链，并确认截断的坏包不会把引擎带崩。

## 已知边界

- TLG0 多图层容器只取第一层。分层立绘（罕见的「合成差分图」）会缺层，
  但资源站的包基本不用。
- TLG7 / `.tlg` 里套 JPEG 的私有变体不支持，遇到会在 `imageError` 里留下
  `decode:tlg:bad-magic`，不会崩。
- 只做解码，不做编码（App 不需要写 TLG）。
