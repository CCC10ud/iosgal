// TJS2Runtime.cpp — M0 实现：官方 TJS2 的可复用实例封装
//
// 设计取舍（都是踩过的坑，不是抽象洁癖）：
//   · 每次 new tTJS() 都会重新建全局对象表与字符串缓存；HostBridge 里"一次
//     调用一次引擎"的形态在诊断时没问题，但 M1 要把宿主对象长期挂上去，
//     所以这里把引擎关进 Impl，start/stop 明确，且支持反复启停（换包）。
//   · 脚本正文一律经由 StorageReader 注入，VM 不直接 open 文件 —— 这样同一份
//     代码在 XP3、目录、内存夹具（测试）三种环境下行为一致。
//   · 所有 TJS 异常都在这里收敛成 Error 结构；上层永远拿不到 C++ 异常，
//     也不会因为一句 throw 把 iOS 进程带下去。
//   · 长期持有的 TJS 值登记成 root（tTJSVariant 自持引用计数），否则下一次
//     标记清除就会把它们回收 —— 这是桥接层最典型的随机崩溃来源。
//
// 编译：与官方 TJS2 核心同一套 flags（见 tools/build_tjs2_test.sh /
// tools/build_tjs2_ios.sh），不要塞进普通 app target。
#include "TJS2Runtime.hpp"

#include "tjsCommHead.h"
#include "tjs.h"
#include "tjsError.h"
#include "tjsVariant.h"

#include <cstring>
#include <memory>

using namespace TJS;

namespace {

std::wstring Utf8ToWide(const std::string& s) {
    std::wstring out;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s.c_str());
    while (*p) {
        uint32_t cp = 0;
        int extra = 0;
        if (*p < 0x80) { cp = *p++; }
        else if ((*p & 0xE0) == 0xC0) { cp = (*p++ & 0x1F); extra = 1; }
        else if ((*p & 0xF0) == 0xE0) { cp = (*p++ & 0x0F); extra = 2; }
        else if ((*p & 0xF8) == 0xF0) { cp = (*p++ & 0x07); extra = 3; }
        else { cp = 0xFFFD; ++p; }
        for (int i = 0; i < extra && (*p & 0xC0) == 0x80; ++i) {
            cp = (cp << 6) | (*p++ & 0x3F);
        }
        out.push_back(static_cast<wchar_t>(cp));
    }
    return out;
}

std::string WideToUtf8(const wchar_t* s) {
    std::string out;
    if (!s) return out;
    while (*s) {
        uint32_t cp = static_cast<uint32_t>(*s++);
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}

std::string VariantToString(const tTJSVariant& v) {
    if (v.Type() == tvtVoid) return "";
    // ttstr 有 tTJSVariant 构造（内部按字符串语义格式化数字/布尔），
    // 不要直接拿 AsStringNoAddRef 的裸指针跨语句保存。
    ttstr s(v);
    return WideToUtf8(s.c_str());
}

// 内存里的 tTJSBinaryStream：编译字节码与加载字节码都用它，测试里也不需要
// 落盘（CI 上没有可写目录的假设）。
class MemoryStream : public tTJSBinaryStream {
public:
    MemoryStream(std::vector<uint8_t> bytes, bool writable)
        : data_(std::move(bytes)), writable_(writable) {}

    tjs_uint64 TJS_INTF_METHOD Seek(tjs_int64 offset, tjs_int whence) override {
        tjs_int64 base = 0;
        if (whence == 1) base = static_cast<tjs_int64>(pos_);
        else if (whence == 2) base = static_cast<tjs_int64>(data_.size());
        tjs_int64 target = base + offset;
        if (target < 0) target = 0;
        if (target > static_cast<tjs_int64>(data_.size())) {
            if (!writable_) target = static_cast<tjs_int64>(data_.size());
            else data_.resize(static_cast<size_t>(target), 0);
        }
        pos_ = static_cast<size_t>(target);
        return pos_;
    }

    tjs_uint TJS_INTF_METHOD Read(void* buffer, tjs_uint read_size) override {
        if (pos_ >= data_.size()) return 0;
        size_t n = data_.size() - pos_;
        if (n > read_size) n = read_size;
        std::memcpy(buffer, data_.data() + pos_, n);
        pos_ += n;
        return static_cast<tjs_uint>(n);
    }

    tjs_uint TJS_INTF_METHOD Write(const void* buffer, tjs_uint write_size) override {
        if (!writable_) return 0;
        if (pos_ + write_size > data_.size()) data_.resize(pos_ + write_size);
        std::memcpy(data_.data() + pos_, buffer, write_size);
        pos_ += write_size;
        return write_size;
    }

    void TJS_INTF_METHOD SetEndOfStorage() override {
        if (writable_) data_.resize(pos_);
    }

    tjs_uint64 TJS_INTF_METHOD GetSize() override { return data_.size(); }

    const std::vector<uint8_t>& bytes() const { return data_; }

private:
    std::vector<uint8_t> data_;
    bool writable_ = false;
    size_t pos_ = 0;
};

}  // namespace

namespace galbox {
namespace tjs {

struct Runtime::Impl {
    tTJS* engine = nullptr;
    StorageReader reader;
    std::map<std::string, tTJSVariant> roots;
    std::function<void(int)> pumpHook;
    int ticks = 0;
};

Runtime::~Runtime() { stop(); }

bool Runtime::start(StorageReader reader, std::string* err) {
    if (impl_ && impl_->engine) {
        if (err) *err = "runtime already started";
        return false;
    }
    error_.clear();
    impl_ = new Impl();
    impl_->reader = std::move(reader);
    try {
        impl_->engine = new tTJS();
    } catch (const eTJS& e) {
        impl_->engine = nullptr;
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        delete impl_;
        impl_ = nullptr;
        return false;
    } catch (...) {
        delete impl_;
        impl_ = nullptr;
        if (err) *err = "tTJS construction failed";
        return false;
    }
    return true;
}

void Runtime::stop() {
    if (!impl_) return;
    // roots 必须先于引擎释放：tTJSVariant 析构时不碰引擎，但顺序反了会留下
    // 悬空引用计数，调试版会直接崩在 Release 里。
    impl_->roots.clear();
    if (impl_->engine) {
        // tTJS 的析构是 protected，只能走引用计数出口；delete 会链接失败/编译拒绝。
        try {
            impl_->engine->Release();
        } catch (...) {
            // Release 失败不该把上层带走；进程里残留一个引擎比崩溃好查。
        }
        impl_->engine = nullptr;
    }
    delete impl_;
    impl_ = nullptr;
}

bool Runtime::running() const { return impl_ && impl_->engine; }

void Runtime::collectGarbage() {
    if (!running()) return;
    try {
        impl_->engine->DoGarbageCollection();
    } catch (...) {
        // GC 中的异常不该把调用方带走；记一句就够。
        error_.set = true;
        error_.message = "garbage collection threw";
    }
}

bool Runtime::execText(const std::string& text, const std::string& name,
                       std::string* result, std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    tTJSVariant value;
    try {
        // 用 tjs_char* 重载：ttstr 重载的 name 参数是 `const ttstr*`，传临时量
        // 的地址容易踩生命周期，宽字符重载最省心。
        const std::wstring wtext = Utf8ToWide(text);
        const std::wstring wname = Utf8ToWide(name);
        impl_->engine->ExecScript(wtext.c_str(), &value, NULL, wname.c_str(), 0);
    } catch (eTJSScriptError& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        error_.block = WideToUtf8(e.GetBlockName());
        error_.line = static_cast<int>(e.GetSourceLine());
        error_.trace = WideToUtf8(e.GetTrace().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (eTJS& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (...) {
        error_.set = true;
        error_.message = "unknown TJS2 exception";
        if (err) *err = error_.message;
        return false;
    }
    if (result) *result = VariantToString(value);
    return true;
}

bool Runtime::execFile(const std::string& path, std::string* result, std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    if (!impl_->reader) {
        if (err) *err = "no storage reader";
        return false;
    }
    std::string text;
    if (!impl_->reader(path, text)) {
        error_.set = true;
        error_.message = "script not found: " + path;
        error_.block = path;
        if (err) *err = error_.message;
        return false;
    }
    return execText(text, path, result, err);
}

bool Runtime::eval(const std::string& expression, std::string* out, std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    tTJSVariant value;
    try {
        const std::wstring wexpr = Utf8ToWide(expression);
        impl_->engine->EvalExpression(wexpr.c_str(), &value, NULL,
                                      TJS_W("eval"), 0);
    } catch (eTJSScriptError& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        error_.block = WideToUtf8(e.GetBlockName());
        error_.line = static_cast<int>(e.GetSourceLine());
        error_.trace = WideToUtf8(e.GetTrace().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (eTJS& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (...) {
        error_.set = true;
        error_.message = "unknown TJS2 exception";
        if (err) *err = error_.message;
        return false;
    }
    if (out) *out = VariantToString(value);
    return true;
}

bool Runtime::compile(const std::string& text, const std::string& name, bool expression,
                      std::vector<uint8_t>* out, std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    if (!out) {
        if (err) *err = "no output";
        return false;
    }
    MemoryStream stream(std::vector<uint8_t>(), true);
    try {
        const std::wstring wtext = Utf8ToWide(text);
        const std::wstring wname = Utf8ToWide(name);
        impl_->engine->CompileScript(wtext.c_str(), &stream, false, false,
                                     expression, wname.c_str(), 0);
    } catch (eTJSScriptError& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        error_.block = WideToUtf8(e.GetBlockName());
        error_.line = static_cast<int>(e.GetSourceLine());
        error_.trace = WideToUtf8(e.GetTrace().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (eTJS& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        return false;
    }
    *out = stream.bytes();
    if (out->empty()) {
        error_.set = true;
        error_.message = "compiler produced no bytecode";
        if (err) *err = error_.message;
        return false;
    }
    return true;
}

bool Runtime::execBytecode(const std::vector<uint8_t>& bytecode, const std::string& name,
                           std::string* result, std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    MemoryStream stream(bytecode, false);
    tTJSVariant value;
    try {
        const std::wstring wname = Utf8ToWide(name);
        impl_->engine->LoadByteCode(&stream, &value, NULL, wname.c_str());
    } catch (eTJSScriptError& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        error_.block = WideToUtf8(e.GetBlockName());
        error_.line = static_cast<int>(e.GetSourceLine());
        error_.trace = WideToUtf8(e.GetTrace().c_str());
        if (err) *err = error_.message;
        return false;
    } catch (eTJS& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        return false;
    }
    if (result) *result = VariantToString(value);
    return true;
}

bool Runtime::retainRoot(const std::string& key, const std::string& expression,
                         std::string* err) {
    error_.clear();
    if (!running()) {
        if (err) *err = "runtime not started";
        return false;
    }
    tTJSVariant value;
    try {
        const std::wstring wexpr = Utf8ToWide(expression);
        impl_->engine->EvalExpression(wexpr.c_str(), &value, NULL,
                                      TJS_W("root"), 0);
    } catch (eTJS& e) {
        error_.set = true;
        error_.message = WideToUtf8(e.GetMessage().c_str());
        if (err) *err = error_.message;
        return false;
    }
    // BREAK: 故意不登记 root
    return true;
}

bool Runtime::rootValue(const std::string& key, std::string* out) const {
    if (!impl_) return false;
    auto it = impl_->roots.find(key);
    if (it == impl_->roots.end()) return false;
    if (out) *out = VariantToString(it->second);
    return true;
}

void Runtime::releaseRoot(const std::string& key) {
    if (impl_) impl_->roots.erase(key);
}

size_t Runtime::rootCount() const { return impl_ ? impl_->roots.size() : 0; }

void Runtime::setPumpHook(std::function<void(int)> hook) {
    if (impl_) impl_->pumpHook = std::move(hook);
}

int Runtime::pump() {
    if (!impl_) return 0;
    // BREAK: 不递增 tick
    // M1 会在这里跑 Timer / onupdate 队列；现在只是一个可观察的 tick 源，
    // 保证事件循环接进来时上层 API 不用改。
    if (impl_->pumpHook) impl_->pumpHook(impl_->ticks);
    return impl_->ticks;
}

int Runtime::pumpCount() const { return impl_ ? impl_->ticks : 0; }

std::string Runtime::version() const {
    return std::to_string(TJSVersionMajor) + "." +
           std::to_string(TJSVersionMinor) + "." +
           std::to_string(TJSVersionRelease);
}

}  // namespace tjs
}  // namespace galbox
