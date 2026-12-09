#import "GBEngineBridge.h"
#import <UIKit/UIKit.h>
#import <ImageIO/ImageIO.h>
#include "XP3Archive.hpp"
#include "KagEngine.hpp"
#include "ScnEngine.hpp"
#include "SpriteLoader.hpp"
#include <vector>
#include <string>
#include <cctype>
#include <cmath>
#include <cstdlib>

// 音频层（libopus + stb_vorbis + 引擎混音）由 tools/build_opus_ios.sh 打成
// native/ThirdParty/opus/build/libgalbox_audio_ios.a，build_native.sh 用
// -force_load 链进来并定义 GALBOX_HAS_AUDIO。库缺失时降级为静音 stub，
// 保证不跑这个脚本也能出包（与 TJS2 的 GALBOX_HAS_TJS2 同一套约定）。
#if defined(GALBOX_HAS_AUDIO)
#include "Audio/AudioSystem.hpp"
// 由 AudioSystem.cpp 导出的构建标记（见该文件注释）；CI 与真机日志都用它。
extern "C" const char *galbox_audio_build_tag(void);
#endif

// M1c: 只有 build_native.sh 检测到 iOS 静态库并定义 GALBOX_HAS_TJS2 时，
// app 才引用 HostBridge 的 C 符号；否则仍可按原配置降级出包。
// 官方 tjs.h 一律不进 ObjC++ 编译单元（编译开关必须与静态库完全一致）。
#if defined(GALBOX_HAS_TJS2)
#include "HostBridge.h"
#endif

static galbox::XP3Archive gArchive;
static galbox::KagRuntime gRuntime;
static BOOL gPackageOpen = NO;
static BOOL gScriptLoaded = NO;
static NSString *gLastError = @"";

static void SetError(const std::string &msg) {
    gLastError = [NSString stringWithUTF8String:msg.c_str()] ?: @"(unknown error)";
}
static std::string ToStd(NSString *s) {
    return std::string([s UTF8String] ? [s UTF8String] : "");
}
static NSString *ToNS(const std::string &s) {
    return [NSString stringWithUTF8String:s.c_str()] ?: @"";
}

static NSString *RunTypeName(galbox::RunType t) {
    using galbox::RunType;
    switch (t) {
        case RunType::Text: return @"text";
        case RunType::Font: return @"font";
        case RunType::Color: return @"color";
        case RunType::Ruby: return @"ruby";
        case RunType::Size: return @"size";
        case RunType::Bold: return @"b";
        case RunType::Italic: return @"i";
        case RunType::Underline: return @"u";
        default: return @"other";
    }
}

static NSDictionary<NSString *, id> *StepToDict(const galbox::Step &s) {
    NSMutableArray<NSString *> *opts = [NSMutableArray array];
    for (const auto &o : s.options) [opts addObject:ToNS(o.text)];
    // Rich-text runs: without them the label can only show one flat string, so
    // colour, size, emphasis and ruby in the .ks tags never reach the screen.
    NSMutableArray<NSDictionary<NSString *, id> *> *runs = [NSMutableArray array];
    for (const auto &r : s.runs) {
        [runs addObject:@{@"type": RunTypeName(r.type),
                          @"text": ToNS(r.text),
                          @"attr": ToNS(r.attr)}];
    }
    NSString *type = @"Error";
    switch (s.type) {
        case galbox::StepType::Say: type = @"Say"; break;
        case galbox::StepType::Narr: type = @"Narr"; break;
        case galbox::StepType::Choice: type = @"Choice"; break;
        case galbox::StepType::Bg: type = @"Bg"; break;
        case galbox::StepType::Image: type = @"Image"; break;
        case galbox::StepType::End: type = @"End"; break;
        default: break;
    }
    return @{
        @"type": type,
        @"who": ToNS(s.who),
        @"text": ToNS(s.text),
        @"bg": ToNS(s.storage),
        @"image": ToNS(s.imageStorage),
        @"sprite": ToNS(s.spriteParams),
        @"layer": ToNS(s.layer),
        @"trans": ToNS(s.transMethod),
        @"transMs": @(s.transMs),
        @"animSprite": ToNS(s.animSprite),
        @"runs": runs,
        @"message": ToNS(s.message),
        @"visited": @(s.visited),
        @"clearPage": @(s.clearPage),
        @"pc": @(s.pc),
        @"options": opts
    };
}

@implementation GBEngineBridge

+ (BOOL)openPackageAtPath:(NSString *)path {
    [self closePackage];
    std::string err;
    if (!gArchive.open(ToStd(path), &err)) { SetError(err); return NO; }
    gPackageOpen = YES;
    gLastError = @"";
#if defined(GALBOX_HAS_TJS2)
    // 把 4 个 TJS2 流工厂指向刚打开的游戏包 + 可写的 Documents。
    NSArray<NSString *> *dirs = NSSearchPathForDirectoriesInDomains(
        NSDocumentDirectory, NSUserDomainMask, YES);
    NSString *storage = dirs.firstObject ?: NSTemporaryDirectory();
    NSString *bundle = [[NSBundle mainBundle] bundlePath] ?: @"";
    if (!GalBoxTJS2Install(&gArchive, [storage UTF8String], [bundle UTF8String])) {
        // 宿主装不上不影响旧的 .ks 路径，但要在 UI 可查。
        SetError("TJS2 宿主安装失败（.ks 路径仍可用）");
    } else {
        // M194：真运行口径 —— 包里有自己的 system/ 时，**用它自己的**
        // MainWindow.tjs / MessageLayer.tjs / Conductor.tjs 和它自己的
        // startup.tjs，宿主只提供原生类面与上屏。这才是「游戏自己跑」；
        // M50 的「一套内置骨架跑所有包」把游戏的 UI 全换成了我们的壳，
        // 屏幕上出现的旁白框、按钮、命令行正文都是壳的产物。
        // 包里没有 system/ 的老式/精简包，才退回内置骨架。
        bool gameHasSystem = false;
        for (const auto &e : gArchive.entries()) {
            std::string n = e.name;
            for (auto &ch : n) if (ch == '\\') ch = '/';
            if (n == "system/Initialize.tjs" || n == "system/MainWindow.tjs" ||
                n == "system/Conductor.tjs") { gameHasSystem = true; break; }
        }
        GalBoxTJS2SetIgnoreGameSystem(gameHasSystem ? 0 : 1);
        GalBoxTJS2SetGameSystemFirst(1);
        // M53：一个游戏一个存档目录。key 用包名（去扩展名），清洗在 host 层
        // 做 —— 包名里什么字符都有（空格、括号、日文），不能直接当路径。
        NSString *key = [[path lastPathComponent] stringByDeletingPathExtension];
        if (key.length == 0) key = @"default";
        GalBoxTJS2SetGameKey([key UTF8String]);
    }
#endif
    // Now that the archive answers read(), arm the mixer against it.
    [self attachAudioToPackage];
    return YES;
}

+ (BOOL)isPackageOpen { return gPackageOpen; }

+ (void)closePackage {
#if defined(GALBOX_HAS_TJS2)
    GalBoxTJS2Uninstall();
#endif
    gArchive.close();
    gPackageOpen = NO;
    [self stopAllAudio];
    [self closeScript];
}

+ (NSString *)lastError { return gLastError; }

+ (NSArray<NSDictionary<NSString *, id> *> *)fileList {
    if (!gPackageOpen) return @[];
    NSMutableArray *out = [NSMutableArray array];
    for (const auto &e : gArchive.entries()) {
        NSMutableArray *parts = [NSMutableArray array];
        for (const auto &seg : e.segments) [parts addObject:@(seg.compressed)];
        [out addObject:@{
            @"name": ToNS(e.name),
            @"orgSize": @(e.orgSize),
            @"arcSize": @(e.arcSize),
            @"hash": @(e.hash),
            @"protected": @(e.protectedFlag),
            @"parts": parts
        }];
    }
    return out;
}

+ (NSData *)dataForFile:(NSString *)name {
    if (!gPackageOpen) { SetError("尚未打开游戏包"); return nil; }
    std::vector<uint8_t> bytes;
    std::string err;
    if (!gArchive.read(ToStd(name), bytes, &err)) { SetError(err); return nil; }
    return [NSData dataWithBytes:bytes.data() length:bytes.size()];
}

// Lower-case an archive path so the filters below stay ASCII-only.
static std::string lowerAscii(std::string s) {
    for (auto &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

+ (NSArray<NSDictionary<NSString *, id> *> *)cgEntries {
    if (!gPackageOpen) return @[];
    NSMutableArray *out = [NSMutableArray array];
    for (const auto &e : gArchive.entries()) {
        std::string low = lowerAscii(e.name);
        bool picture = low.size() > 4 &&
            (low.compare(low.size() - 4, 4, ".png") == 0 ||
             low.compare(low.size() - 4, 4, ".jpg") == 0 ||
             low.compare(low.size() - 5, 5, ".jpeg") == 0);
        if (!picture) continue;
        size_t sep = low.find_last_of("\\/");
        std::string dir = sep == std::string::npos ? std::string() : low.substr(0, sep);
        if (dir.find("evimage") == std::string::npos &&
            dir.find("thum") == std::string::npos) continue;
        [out addObject:@{@"name": ToNS(e.name),
                         @"dir": ToNS(dir),
                         @"bytes": @(e.orgSize)}];
    }
    return out;
}

+ (NSData *)thumbnailForFile:(NSString *)name maxPixel:(NSInteger)maxPixel {
    NSData *raw = [self dataForFile:name];
    if (!raw) return nil;
    CGImageSourceRef src = CGImageSourceCreateWithData((__bridge CFDataRef)raw, NULL);
    if (!src) { SetError("图片无法解码：" + ToStd(name)); return nil; }
    NSDictionary *opts = @{(id)kCGImageSourceCreateThumbnailFromImageAlways: @YES,
                           (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
                           (id)kCGImageSourceThumbnailMaxPixelSize: @(MAX(64, maxPixel))};
    CGImageRef img = CGImageSourceCreateThumbnailAtIndex(src, 0, (__bridge CFDictionaryRef)opts);
    CFRelease(src);
    if (!img) { SetError("生成缩略图失败：" + ToStd(name)); return nil; }
    UIImage *ui = [UIImage imageWithCGImage:img];
    CGImageRelease(img);
    return UIImageJPEGRepresentation(ui, 0.82);
}

+ (BOOL)loadScript:(NSString *)ksText {
    std::string err;
    gScriptLoaded = gRuntime.loadText(ToStd(ksText), &err) ? YES : NO;
    if (!gScriptLoaded) { SetError(err); return NO; }
    gLastError = @"";
    // `current()` already shows the first line, so its successor's voice is
    // what has to be ready by the time the player taps.
    [self prefetchNextVoice];
    return YES;
}

+ (BOOL)loadScnFromPackageWithLang:(NSInteger)langIndex {
    if (!gPackageOpen) { SetError("尚未打开游戏包"); return NO; }
    // 找包内第一个编译场景：优先 scenario 目录下的 *.ks.scn，否则任意 *.scn。
    NSString *scnName = nil;
    for (const auto &e : gArchive.entries()) {
        NSString *n = ToNS(e.name);
        NSString *low = [n lowercaseString];
        if ([low hasSuffix:@".ks.scn"] &&
            ([low containsString:@"scenario/"] || [low containsString:@"scn/"])) {
            scnName = n; break;
        }
    }
    if (!scnName) {
        for (const auto &e : gArchive.entries()) {
            NSString *low = [ToNS(e.name) lowercaseString];
            if ([low hasSuffix:@".ks.scn"] || [low hasSuffix:@".scn"]) {
                scnName = ToNS(e.name); break;
            }
        }
    }
    if (!scnName) { SetError("包内没有可运行的 .scn 编译场景"); return NO; }

    std::vector<uint8_t> bytes;
    std::string err;
    if (!gArchive.read(ToStd(scnName), bytes, &err)) { SetError(err); return NO; }

    // 资源名解析：SCN 里的裸名（"空_青空"）→ 包内真实路径
    // （"bgimage\空_青空.png"），让渲染层能直接从包里取到字节。
    galbox::ScnResult res = galbox::scnToKagScript(bytes, (int)langIndex,
        [](const std::string &bare) { return gArchive.resolveResource(bare); });
    if (!res.ok) { SetError(res.error); return NO; }

    // A new scene starts with fresh audio: otherwise the previous chapter's
    // BGM keeps playing whenever the new scene opens without a bgm snapshot.
    [self stopAllAudio];
    gScriptLoaded = gRuntime.load(res.script, &err) ? YES : NO;
    if (!gScriptLoaded) { SetError(err); return NO; }
    gLastError = @"";
    [self prefetchNextVoice];
    return YES;
}

+ (BOOL)loadScnAtPath:(NSString *)archivePath
              startLabel:(NSString *)startLabel
                    lang:(NSInteger)langIndex {
    if (!gPackageOpen) { SetError("尚未打开游戏包"); return NO; }
    std::vector<uint8_t> bytes;
    std::string err;
    if (!gArchive.read(ToStd(archivePath), bytes, &err)) { SetError(err); return NO; }

    galbox::ScnResult res = galbox::scnToKagScript(bytes, (int)langIndex,
        [](const std::string &bare) { return gArchive.resolveResource(bare); });
    if (!res.ok) { SetError(res.error); return NO; }

    // A new scene starts with fresh audio: otherwise the previous chapter's
    // BGM keeps playing whenever the new scene opens without a bgm snapshot.
    [self stopAllAudio];
    gScriptLoaded = gRuntime.load(res.script, &err) ? YES : NO;
    if (!gScriptLoaded) { SetError(err); return NO; }

    // Optional start label: "*com_part_1" or "com_part_1".
    // jumpToLabel() returns a Step (Error on failure) and would leave the
    // runtime in an error state, so the label is checked first and we only
    // jump when it really exists in this scenario.
    std::string label = ToStd(startLabel);
    if (!label.empty()) {
        if (label[0] == '*') label = label.substr(1);
        const auto &labels = gRuntime.script().labels;
        if (labels.find(label) != labels.end()) {
            galbox::Step jumped = gRuntime.jumpToLabel(label);
            if (jumped.type == galbox::StepType::Error) {
                NSLog(@"[GalBox][SCN] 跳转到标签失败: %@", startLabel);
            }
        } else {
            // The label is not in this scenario; keep playing from the top
            // rather than failing the whole load.
            NSLog(@"[GalBox][SCN] 起始标签不在此场景内: %@", startLabel);
        }
    }
    gLastError = @"";
    [self prefetchNextVoice];
    return YES;
}

+ (NSArray<NSDictionary<NSString *, id> *> *)scnList {
    if (!gPackageOpen) return @[];
    // The catalogue lives at scn\scenelist.scn in the compiled-scenario games.
    NSString *catalogue = nil;
    for (const auto &e : gArchive.entries()) {
        NSString *low = [ToNS(e.name) lowercaseString];
        if ([low hasSuffix:@"scenelist.scn"]) { catalogue = ToNS(e.name); break; }
    }
    if (!catalogue) return @[];
    std::vector<uint8_t> bytes;
    std::string err;
    if (!gArchive.read(ToStd(catalogue), bytes, &err)) return @[];

    std::vector<galbox::ScnListEntry> entries;
    if (!galbox::parseScnList(bytes, entries, &err)) return @[];

    NSMutableArray *out = [NSMutableArray array];
    for (const auto &e : entries) {
        // Map the catalogue's storage ("114・芳乃－ＥＰver1.01.ks") onto the
        // archive's compiled file ("scn\\114・芳乃－ＥＰver1.01.ks.scn").
        std::string path = gArchive.resolveResource(e.storage + ".scn");
        if (path.empty()) path = gArchive.resolveResource(e.storage);
        [out addObject:@{
            @"storage": ToNS(e.storage),
            @"target": ToNS(e.target),
            @"title": ToNS(e.title),
            @"textCount": @(e.textCount),
            @"archivePath": ToNS(path)
        }];
    }
    return out;
}

+ (NSArray<NSDictionary<NSString *, id> *> *)spriteLayersForStand:(NSString *)standName
                                                             dress:(NSString *)dress
                                                              face:(NSString *)face {
    if (!gPackageOpen) return @[];
    std::vector<galbox::SpritePiece> pieces;
    std::string err;
    if (!galbox::spriteLayersFor(gArchive, ToStd(standName), ToStd(dress), ToStd(face),
                                 pieces, &err)) {
        NSLog(@"[GalBox][Sprite] 选层失败: %s", err.c_str());
        return @[];
    }
    NSMutableArray *out = [NSMutableArray array];
    for (const auto &p : pieces) {
        [out addObject:@{
            @"path": ToNS(p.archivePath),
            @"left": @(p.left),
            @"top": @(p.top),
            @"width": @(p.width),
            @"height": @(p.height),
            @"layerId": @(p.layerId),
            @"name": ToNS(p.layerName)
        }];
    }
    return out;
}

+ (NSDictionary<NSString *, id> *)spriteCanvasForStand:(NSString *)standName {
    if (!gPackageOpen) return @{};
    galbox::SpriteSheet sheet;
    std::string err;
    if (!galbox::loadSpriteSheet(gArchive, ToStd(standName), sheet, &err)) return @{};
    return @{ @"width": @(sheet.canvasWidth), @"height": @(sheet.canvasHeight) };
}

+ (NSDictionary<NSString *, id> *)currentStep {
    if (!gScriptLoaded) return @{@"type": @"Error", @"message": @"剧本未载入"};
    return StepToDict(gRuntime.current());
}

+ (NSDictionary<NSString *, id> *)advance {
    if (!gScriptLoaded) return @{@"type": @"Error", @"message": @"剧本未载入"};
    NSDictionary *step = StepToDict(gRuntime.advance());
    [self prefetchNextVoice];
    return step;
}

+ (NSDictionary<NSString *, id> *)choose:(NSInteger)index {
    if (!gScriptLoaded) return @{@"type": @"Error", @"message": @"剧本未载入"};
    NSDictionary *step = StepToDict(gRuntime.choose((int)index));
    [self prefetchNextVoice];
    return step;
}

+ (NSString *)saveState {
    std::string out;
    gRuntime.save(out);
    // The engine saves pc/背景/立绘名/变量/履历. Music and ambient loops live in
    // AudioSystem, so a save that stopped there restored a silent, layerless
    // scene: BGM gone and nobody on screen.
    galbox::AudioSystem::Snapshot s = galbox::AudioSystem::instance().snapshot();
    char buf[320];
    std::string line = "\nGBAUDIO ";
    if (s.bgm && !s.bgmName.empty()) {
        std::snprintf(buf, sizeof(buf), "%s|%.3f|%d", s.bgmName.c_str(), s.bgmVolume,
                      s.bgmLoop ? 1 : 0);
        line += buf;
    } else {
        line += "|-1|0";
    }
    out += line;
    out += "\nGBLSE ";
    out += s.seLoopNames;
    return ToNS(out);
}

+ (BOOL)restoreState:(NSString *)state {
    // Split the bridge sections off, hand the engine only what it owns.
    std::string all = ToStd(state);
    std::string engine;
    std::string audioLine, lseLine;
    size_t pos = 0;
    while (pos <= all.size()) {
        size_t nl = all.find('\n', pos);
        if (nl == std::string::npos) nl = all.size();
        std::string row = all.substr(pos, nl - pos);
        if (row.compare(0, 8, "GBAUDIO ") == 0) audioLine = row.substr(8);
        else if (row.compare(0, 6, "GBLSE ") == 0) lseLine = row.substr(6);
        else if (row.empty() || row.compare(0, 7, "GBSAVE1") == 0) {
            if (!engine.empty()) engine += '\n';
            engine += row;
        }
        if (nl == all.size()) break;
        pos = nl + 1;
    }

    std::string err;
    if (!gRuntime.restore(engine, &err)) { SetError(err); return NO; }
    gScriptLoaded = YES;

    galbox::AudioSystem& audio = galbox::AudioSystem::instance();
    audio.stopBgm(0);
    audio.stopAllSeLoops(0);
    if (!audioLine.empty()) {
        std::string name = audioLine.substr(0, audioLine.find('|'));
        std::string rest = audioLine.find('|') == std::string::npos
                         ? std::string() : audioLine.substr(audioLine.find('|') + 1);
        double vol = -1.0;
        int loop = 0;
        size_t bar = rest.find('|');
        if (bar != std::string::npos) {
            vol = std::atof(rest.substr(0, bar).c_str());
            loop = std::atoi(rest.substr(bar + 1).c_str());
        }
        if (!name.empty()) audio.playBgm(name, loop != 0, (float)vol, 0);
    }
    // "lse=sound\雨.ogg,lse2=..." back into per-device loop channels.
    size_t p = 0;
    while (p < lseLine.size()) {
        size_t comma = lseLine.find(',', p);
        std::string item = lseLine.substr(p, (comma == std::string::npos ? lseLine.size() : comma) - p);
        size_t eq = item.find('=');
        if (eq != std::string::npos) {
            audio.playSeLoop(item.substr(0, eq), item.substr(eq + 1), 100.0f);
        }
        if (comma == std::string::npos) break;
        p = comma + 1;
    }
    return YES;
}

+ (NSArray<NSDictionary<NSString *, id> *> *)history {
    NSMutableArray *out = [NSMutableArray array];
    for (const auto &h : gRuntime.history())
        [out addObject:@{@"pc": @(h.pc), @"who": ToNS(h.who), @"text": ToNS(h.text)}];
    return out;
}

+ (BOOL)jumpToHistory:(NSInteger)index {
    return gRuntime.jumpToHistory((int)index) ? YES : NO;
}

+ (void)closeScript { gScriptLoaded = NO; }

+ (NSString *)detectEngineAtPath:(NSString *)path {
    NSFileManager *fm = [NSFileManager defaultManager];
    BOOL isDir = NO;
    if (![fm fileExistsAtPath:path isDirectory:&isDir]) return @"unknown";
    NSArray *names = nil;
    if (isDir) {
        // Kirikiroid2-style: recursive-ish signature probe over the top levels.
        NSMutableArray *all = [NSMutableArray array];
        NSDirectoryEnumerator *en = [fm enumeratorAtPath:path];
        NSString *f = nil;
        while ((f = [en nextObject])) {
            [all addObject:f.lastPathComponent.lowercaseString];
            if (all.count > 4000) break;
        }
        names = all;
    } else {
        NSString *ext = path.pathExtension.lowercaseString;
        if ([ext isEqualToString:@"xp3"]) return @"kirikiri";
        return @"unknown";
    }
    BOOL hasXP3 = [names containsObject:@"data.xp3"] || [names containsObject:@"startup.tjs"];
    BOOL hasNS = [names containsObject:@"nscript.dat"] || [names containsObject:@"0.txt"];
    BOOL hasRenpy = [names containsObject:@"renpy"] || [names containsObject:@"game"];
    BOOL hasKag = NO;
    for (NSString *n in names) if ([n hasSuffix:@".ks"]) { hasKag = YES; break; }
    if (hasXP3 || hasKag) return @"kirikiri";
    if (hasNS) return @"onscripter";
    if (hasRenpy) return @"renpy";
    return @"kag-script";
}

+ (BOOL)hasTJS2Startup {
    if (!gPackageOpen) return NO;
    for (const auto &e : gArchive.entries()) {
        NSString *low = [ToNS(e.name) lowercaseString];
        if ([low isEqualToString:@"startup.tjs"] ||
            [low hasSuffix:@"/startup.tjs"]) {
            return YES;
        }
    }
    return NO;
}

+ (NSDictionary<NSString *, id> *)tjs2SmokeTest {
#if defined(GALBOX_HAS_TJS2)
    if (!gPackageOpen)
        return @{@"ok": @NO, @"reason": @"尚未打开游戏包"};

    // 挑一个包内的 ASCII 脚本名作为 Array.load 探针；找不到就传空串，
    // 冒烟仍然会跑 eval + Array.save（宿主写）。
    NSString *probe = @"";
    for (const auto &e : gArchive.entries()) {
        NSString *n = ToNS(e.name);
        NSString *low = [n lowercaseString];
        if (![low hasSuffix:@".ks"] && ![low hasSuffix:@".tjs"]) continue;
        BOOL ascii = YES;
        for (NSUInteger i = 0; i < n.length; ++i) {
            if ([n characterAtIndex:i] > 127) { ascii = NO; break; }
        }
        if (ascii) { probe = n; break; }
    }

    char *json = GalBoxTJS2SmokeTest([probe UTF8String]);
    if (!json) return @{@"ok": @NO, @"reason": @"TJS2 冒烟返回空结果"};
    NSString *text = [NSString stringWithUTF8String:json] ?: @"";
    GalBoxTJS2Free(json);

    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![parsed isKindOfClass:[NSDictionary class]]) {
        return @{@"ok": @NO, @"reason": @"冒烟结果解析失败", @"raw": text};
    }
    NSMutableDictionary *out = [NSMutableDictionary dictionaryWithDictionary:parsed];
    out[@"probeFile"] = probe;
    out[@"tjs2Linked"] = @(GalBoxTJS2Available() != 0);
    return out;
#else
    return @{@"ok": @NO, @"reason": @"本包未链接 iOS TJS2（GALBOX_HAS_TJS2 未定义）"};
#endif
}

+ (NSString *)tjs2GameKey {
#if defined(GALBOX_HAS_TJS2)
    const char *k = GalBoxTJS2GameKey();
    return k ? ([NSString stringWithUTF8String:k] ?: @"") : @"";
#else
    return @"";
#endif
}

// M51：把引擎的原始报错翻成玩家看得懂的一句话。失败时 UI 只显示 friendly，
// 原文收进详情（点开才看），不要一上来糊一屏 TJS 堆栈。
+ (NSDictionary<NSString *, id> *)diagnoseError:(nullable NSString *)error
                                          where:(nullable NSString *)where {
#if defined(GALBOX_HAS_TJS2)
    char *json = GalBoxTJS2Diagnose(error.UTF8String, where.UTF8String);
    if (!json) return @{@"code": @"unknown", @"friendly": @"这个包没能跑起来"};
    NSString *text = [NSString stringWithUTF8String:json] ?: @"";
    GalBoxTJS2Free(json);
    id parsed = [NSJSONSerialization JSONObjectWithData:
                     [text dataUsingEncoding:NSUTF8StringEncoding]
                                                 options:0
                                                   error:nil];
    return [parsed isKindOfClass:[NSDictionary class]]
               ? parsed
               : @{@"code": @"unknown", @"friendly": text};
#else
    return @{@"code": @"unknown", @"friendly": @"本包未链接 TJS2"};
#endif
}

// M50：兼容模式开关。默认开（启动器口径），留一个口子给「跑原生 system/」
// 的调试场景——关掉就能看到游戏自己的 polyfill 在缺哪个原生类上炸。
+ (void)tjs2SetIgnoreGameSystem:(BOOL)on {
#if defined(GALBOX_HAS_TJS2)
    GalBoxTJS2SetIgnoreGameSystem(on ? 1 : 0);
#endif
}

+ (BOOL)tjs2IgnoreGameSystem {
#if defined(GALBOX_HAS_TJS2)
    return GalBoxTJS2IgnoreGameSystem() ? YES : NO;
#else
    return NO;
#endif
}

+ (void)tjs2SetRetainEngine:(BOOL)on {
#if defined(GALBOX_HAS_TJS2)
    GalBoxTJS2SetRetainEngine(on ? 1 : 0);
#endif
}

+ (nullable NSDictionary<NSString *, id> *)tjs2AdvanceTap {
#if defined(GALBOX_HAS_TJS2)
    char *json = GalBoxTJS2AdvanceTap();
    if (!json) return @{@"ok": @NO, @"reason": @"点击推进返回空结果"};
    NSString *text = [NSString stringWithUTF8String:json] ?: @"";
    GalBoxTJS2Free(json);
    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    return [parsed isKindOfClass:[NSDictionary class]] ? parsed
                                                      : @{@"ok": @NO, @"raw": text};
#else
    return @{@"ok": @NO, @"reason": @"本包未链接 iOS TJS2（GALBOX_HAS_TJS2 未定义）"};
#endif
}

// M38：自动模式的一拍。TJS 侧自己按 1.2 秒的闸门判断要不要真的推进，
// 这边只负责「按帧喂拍」——不点屏幕也能走，但不会抢玩家的点。
+ (BOOL)tjs2TapAtX:(double)x y:(double)y {
#if defined(GALBOX_HAS_TJS2)
    return GalBoxTJS2TapAt(x, y) ? YES : NO;
#else
    return NO;
#endif
}

+ (int)tjs2AutoTick {
#if defined(GALBOX_HAS_TJS2)
    return GalBoxTJS2AutoTick();
#else
    return 0;
#endif
}

+ (NSDictionary<NSString *, id> *)tjs2ExecStartup {
#if defined(GALBOX_HAS_TJS2)
    if (!gPackageOpen)
        return @{@"ok": @NO, @"reason": @"尚未打开游戏包"};

    NSString *entry = nil;
    for (const auto &e : gArchive.entries()) {
        NSString *n = ToNS(e.name);
        NSString *low = [n lowercaseString];
        if ([low isEqualToString:@"startup.tjs"] ||
            [low hasSuffix:@"/startup.tjs"]) { entry = n; break; }
    }
    if (!entry) return @{@"ok": @NO, @"reason": @"包内没有 startup.tjs"};

    // 注意：这是诊断入口，caller 必须放后台队列。商业 startup.tjs 会递归
    // 加载 Initialize.tjs 等系统脚本，M2b 之前必然在缺原生类处抛异常；
    // 绝不能在主线程同步执行（可能长循环/等待）。
    char *json = GalBoxTJS2ExecScript([entry UTF8String], NULL);
    if (!json) return @{@"ok": @NO, @"reason": @"执行返回空结果"};
    NSString *text = [NSString stringWithUTF8String:json] ?: @"";
    GalBoxTJS2Free(json);

    NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
    id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
    if (![parsed isKindOfClass:[NSDictionary class]]) {
        return @{@"ok": @NO, @"reason": @"结果解析失败", @"raw": text};
    }
    NSMutableDictionary *out = [NSMutableDictionary dictionaryWithDictionary:parsed];
    out[@"entryFile"] = entry;
    // M51：失败就当场翻人话，免得 UI 层各自解释一遍。
    if (![parsed[@"ok"] boolValue]) {
        out[@"diagnosis"] = [self diagnoseError:parsed[@"error"]
                                         where:parsed[@"fatalBlock"]];
    }
    return out;
#else
    return @{@"ok": @NO, @"reason": @"本包未链接 iOS TJS2（GALBOX_HAS_TJS2 未定义）"};
#endif
}

+ (nullable NSString *)visualSnapshotJSON {
#if defined(GALBOX_HAS_TJS2)
    char *json = GalBoxTJS2VisualSnapshot();
    if (!json) return nil;
    NSString *text = [NSString stringWithUTF8String:json];
    GalBoxTJS2Free(json);
    return text;
#else
    return nil;
#endif
}

+ (NSDictionary<NSString *, id> *)tjs2VisualDemo {
#if defined(GALBOX_HAS_TJS2)
    char *json = GalBoxTJS2RunVisualDemo();
    if (!json) return @{@"ok": @NO, @"reason": @"场景图演示执行失败（宿主未就绪）"};
    NSString *text = [NSString stringWithUTF8String:json];
    GalBoxTJS2Free(json);
    if (!text) return @{@"ok": @NO, @"reason": @"场景图演示结果不是 UTF-8"};
    return @{@"ok": @YES, @"snapshot": text};
#else
    return @{@"ok": @NO, @"reason": @"本包未链接 iOS TJS2（GALBOX_HAS_TJS2 未定义）"};
#endif
}

#pragma mark - Audio

#if defined(GALBOX_HAS_AUDIO)
// One place where a KAG audio verb becomes a mixer call. Volume in the game
// data is 0..100; the mixer wants 0..1, so it is scaled here and never assumed
// to be 1.0 when the tag omitted it (keep current level instead).
static void HandleAudioCue(const std::string &verb, const std::string &storage,
                           double volume, bool loop, int fadeMs) {
    galbox::AudioSystem &audio = galbox::AudioSystem::instance();
    const float v = (volume >= 0.0) ? (float)(volume / 100.0) : 1.0f;
    if (verb == "playbgm" || verb == "fadeinbgm") {
        audio.playBgm(storage, loop, v, fadeMs > 0 ? fadeMs : 0);
    } else if (verb == "bgmvolume") {
        audio.setBgmVolume(v);
    } else if (verb == "stopbgm") {
        audio.stopBgm(fadeMs);
    } else if (verb == "fadeoutbgm") {
        audio.stopBgm(fadeMs > 0 ? fadeMs : 1000);
    } else if (verb == "playvoice") {
        audio.playVoice(storage, v);
    } else if (verb == "stopvoice") {
        audio.stopVoice(fadeMs);
    } else if (verb == "playse" || verb == "wave") {
        audio.playSe(storage, v);
    } else if (verb == "stopse") {
        audio.stopSe(fadeMs);
    } else if (verb.compare(0, 4, "play") == 0 && verb.find("lse") == 4) {
        // Ambient loops: playlse / playlse2 / playlse3, one channel per device,
        // because rain and wind must be able to sound at the same time.
        audio.playSeLoop(verb.substr(4), storage, v);
    } else if (verb.compare(0, 4, "stop") == 0 && verb.find("lse") == 4) {
        audio.stopSeLoop(verb.substr(4), fadeMs > 0 ? fadeMs : 250);
    }
}

// M12：TJS2 那条链的声音出口。BGM.tjs / SE.tjs 走 open()+play() 下来，
// 骨架把它们挂到宿主 GalBoxSound.play，宿主再回调这里 —— 于是 KAG 播放链路
// 和 TJS2 真跑链路用的是**同一个混音器**，不会出现「BGM 响、语音哑」。
extern "C" void GalBoxTJS2SetSoundSink(
    void *ctx, void (*fn)(void *, const char *, const char *, double, int));

static void GalBoxTJSSoundAdapter(void *ctx, const char *verb,
                                 const char *storage, double volume, int loop) {
    (void)ctx;
    if (!verb || !storage) return;
    HandleAudioCue(std::string(verb), std::string(storage), volume, loop != 0, 0);
}

+ (void)attachAudioToPackage {
    galbox::AudioSystem &audio = galbox::AudioSystem::instance();    // 打一行设备日志：既方便真机排查，也让 CI 能在二进制里用 strings 找到
    // GBAUDIO_V1_LIBOPUS_STB（证明音频层不是「编过但被 dead_strip 丢掉」）。
    NSLog(@"[GalBox][audio] audio layer attached: %s", galbox_audio_build_tag());
    // The loader reads straight out of the open archive; when no package is
    // open it reports failure so playback degrades to silence instead of
    // reading a half-initialised archive.
    audio.setResourceLoader([](const std::string &name, std::vector<uint8_t> &out) -> bool {
        if (!gPackageOpen) return false;
        // Accept bare stems too ("bgm10"), which is what a script may emit
        // before the resolver ran.
        std::string path = gArchive.resolveResource(name);
        if (path.empty()) path = name;
        std::string err;
        return gArchive.read(path, out, &err);
    });
    gRuntime.setAudioSink(&HandleAudioCue);
    // 同一条路给 TJS2：引擎在 attachAudio 之前就装好了，所以 sink 是全局的。
    GalBoxTJS2SetSoundSink(nullptr, &GalBoxTJSSoundAdapter);
}

+ (void)prefetchNextVoice {
    // Look ahead to the next not-yet-executed [playvoice] and decode it now.
    // The storage string is passed through untouched: playVoice() will ask for
    // exactly that name, and the preload cache is keyed on it.
    const std::string next = gRuntime.peekNextVoice();
    if (next.empty()) return;
    galbox::AudioSystem::instance().preloadVoice(next);
}

+ (NSInteger)renderAudio:(float *)buffer frames:(NSInteger)frames {
    if (!buffer || frames <= 0) return 0;
    int n = (int)frames;
    if (n > galbox::AudioSystem::kMaxRenderFrames)
        n = galbox::AudioSystem::kMaxRenderFrames;
    galbox::AudioSystem::instance().render(buffer, n);
    return (NSInteger)n;
}

+ (NSDictionary<NSString *, id> *)audioStatus {
    galbox::AudioSystem::Snapshot s = galbox::AudioSystem::instance().snapshot();
    return @{
        @"bgm": @(s.bgm),
        @"voice": @(s.voice),
        @"se": @(s.se),
        @"bgmName": ToNS(s.bgmName),
        @"voiceName": ToNS(s.voiceName),
        @"bgmSeconds": @(s.bgmSeconds),
        @"bgmLength": @(s.bgmLength),
        @"lastError": ToNS(s.lastError),
        @"master": @(galbox::AudioSystem::instance().masterVolume())
    };
}

+ (BOOL)playAudioStorage:(NSString *)storage volume:(double)volume loop:(BOOL)loop {
    if (!gPackageOpen) { SetError("尚未打开游戏包"); return NO; }
    std::string path = gArchive.resolveResource(ToStd(storage));
    if (path.empty()) path = ToStd(storage);
    float v = (float)(volume <= 0.0 ? 1.0 : volume);
    return galbox::AudioSystem::instance().playBgm(path, loop != NO, v, 0) ? YES : NO;
}

+ (void)stopAllAudio {
    galbox::AudioSystem::instance().stopAll();
}

+ (void)setMasterVolume:(double)volume {
    galbox::AudioSystem::instance().setMasterVolume((float)volume);
}

+ (double)masterVolume {
    return (double)galbox::AudioSystem::instance().masterVolume();
}

#else  // GALBOX_HAS_AUDIO not defined: silent stubs, app still builds.

+ (void)attachAudioToPackage {}
+ (NSInteger)renderAudio:(float *)buffer frames:(NSInteger)frames { return 0; }
+ (NSDictionary<NSString *, id> *)audioStatus {
    return @{@"bgm": @NO, @"voice": @NO, @"se": @0,
             @"bgmName": @"", @"voiceName": @"",
             @"bgmSeconds": @0, @"bgmLength": @0,
             @"lastError": @"本包未链接音频层（GALBOX_HAS_AUDIO 未定义，"
                           @"请跑 tools/build_opus_ios.sh）",
             @"master": @1};
}
+ (BOOL)playAudioStorage:(NSString *)storage volume:(double)volume loop:(BOOL)loop {
    return NO;
}
+ (void)stopAllAudio {}
+ (void)setMasterVolume:(double)volume {}
+ (double)masterVolume { return 1.0; }
+ (void)prefetchNextVoice {}

#endif

@end
