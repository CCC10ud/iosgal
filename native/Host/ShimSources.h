// 骨架源码的内嵌表（由 tools/gen_shim_sources.py 生成）。
// 通过本头文件暴露，避免 HostBridge.cpp 依赖生成的 .cpp 内部符号。
#ifndef GALBOX_SHIM_SOURCES_H
#define GALBOX_SHIM_SOURCES_H

namespace galbox {
namespace host {

struct GalBoxShimSource {
    const char *path;
    const char *tag;
    const char *src;
    unsigned int len;
};

const GalBoxShimSource *GalBoxShims();
int GalBoxShimCount();

} // namespace host
} // namespace galbox

#endif
