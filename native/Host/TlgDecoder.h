// TLG 解码器（Kirikiri 图像格式）。
//
// 支持：
//   - TLG5.0 raw  （LZSS + 逐行差分，3/4/1 通道）
//   - TLG6.0 raw  （Golomb-Rice + 32 种行滤波，3/4/1 通道）
//   - TLG0.0 sds  容器（取第一幅图，其余层忽略）
//   - XXXYYY / XXXZZZ / JKMXE8 这三种「单字节 XOR 混淆」变体
//
// 算法来源：libtlg-rs 0.2.4（MIT/Apache 双许可）的 load_tlg.rs / tvpgl.rs / stream.rs，
// 逐函数移植到 C++14，保持同样的边界与位序。TLG 是 galgame 资源站里最常见的
// 立绘/背景格式，没有它「看得见」这条指标基本不可能达成。
#pragma once

#include <cstddef>
#include <string>
#include <vector>

// 只嗅 11 字节魔数，不做解码。
bool TlgIsTlg(const unsigned char *data, size_t size);

// 解成 RGBA8888（行优先、无 padding）。w/h 输出像素尺寸。
bool TlgDecode(const std::vector<unsigned char> &in,
               std::vector<unsigned char> &rgba,
               int *w, int *h, std::string *err);
