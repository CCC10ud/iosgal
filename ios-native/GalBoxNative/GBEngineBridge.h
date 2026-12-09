// Objective-C surface of the C++ engine. Swift sees only Foundation types;
// no C++ headers leak through the bridging header.
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface GBEngineBridge : NSObject

+ (BOOL)openPackageAtPath:(NSString *)path NS_SWIFT_NAME(openPackage(atPath:));
+ (BOOL)isPackageOpen;
+ (void)closePackage;
+ (NSString *)lastError;

+ (NSArray<NSDictionary<NSString *, id> *> *)fileList;
+ (nullable NSData *)dataForFile:(NSString *)name NS_SWIFT_NAME(data(forFile:));

// Pictures of the open package that the platform can actually decode, so the
// CG gallery lists only what it can show (Kirikiri's .tlg needs a decoder we
// do not ship). Every item has: name (archive path) / dir / bytes.
+ (NSArray<NSDictionary<NSString *, id> *> *)cgEntries NS_SWIFT_NAME(cgEntries());

// Downsampled JPEG of one archive picture, decoded off the caller's back with
// ImageIO so a gallery never materialises a 1280x720 bitmap per cell.
+ (nullable NSData *)thumbnailForFile:(NSString *)name maxPixel:(NSInteger)maxPixel
    NS_SWIFT_NAME(thumbnail(forFile:maxPixel:));

+ (BOOL)loadScript:(NSString *)ksText;

// 完整引擎执行第二步：从已打开的游戏包里找一个编译场景 (.scn)，
// 用 C++ ScnEngine 解析并翻译成 KagScript 后载入 gRuntime。langIndex
// 选择对白语言（0=日文 1=英文 2=简中 3=繁中）。找不到 .scn 返回 NO。
+ (BOOL)loadScnFromPackageWithLang:(NSInteger)langIndex
    NS_SWIFT_NAME(loadScnFromPackage(lang:));

// Load a specific compiled scenario by its archive path and start label.
// `archivePath` is the path inside the package (e.g. "scn\\114・芳乃－ＥＰver1.01.ks.scn"),
// `startLabel` may be empty to begin at the first scene. Returns NO with
// lastError set when the file cannot be read or parsed.
+ (BOOL)loadScnAtPath:(NSString *)archivePath
              startLabel:(NSString *)startLabel
                    lang:(NSInteger)langIndex
    NS_SWIFT_NAME(loadScn(atPath:startLabel:lang:));

// The compiled scenario catalogue ("scenelist.scn") of the open package.
// Returns an array of dictionaries with keys: storage / target / title /
// textCount / archivePath. Empty when the package has no catalogue.
+ (NSArray<NSDictionary<NSString *, id> *> *)scnList;

// Layers that make up one character pose. `standName` is the archive path of
// the .stand file (e.g. "fgimage\\芳乃.stand"), dress/face are the values the
// compiled scenario carries (e.g. "私服" / "04" / "04h" / "03n").
// Every item has: path (archive path of the image), left, top, width, height.
// Returns an empty array when the character cannot be resolved.
+ (NSArray<NSDictionary<NSString *, id> *> *)spriteLayersForStand:(NSString *)standName
                                                             dress:(NSString *)dress
                                                              face:(NSString *)face
    NS_SWIFT_NAME(spriteLayers(stand:dress:face:));

// Canvas size declared by the character's layer table, so the platform can
// allocate a bitmap of the right size before blending the layers.
+ (NSDictionary<NSString *, id> *)spriteCanvasForStand:(NSString *)standName
    NS_SWIFT_NAME(spriteCanvas(stand:));

+ (NSDictionary<NSString *, id> *)currentStep;
+ (NSDictionary<NSString *, id> *)advance;
+ (NSDictionary<NSString *, id> *)choose:(NSInteger)index;
+ (NSString *)saveState;
+ (BOOL)restoreState:(NSString *)state;
+ (NSArray<NSDictionary<NSString *, id> *> *)history;
+ (BOOL)jumpToHistory:(NSInteger)index;
+ (void)closeScript;

// Kirikiroid2-style signature detection: returns the engine id for a folder.
+ (NSString *)detectEngineAtPath:(NSString *)path NS_SWIFT_NAME(detectEngine(atPath:));

// YES when the currently open package contains a TJS2 entry point (startup.tjs).
// The TJS2 engine itself runs since M1c; the KAG layer on top of it is M2.
+ (BOOL)hasTJS2Startup NS_SWIFT_NAME(hasTJS2Startup());

// Milestone 1c: really run the vendored TJS2 engine inside the app.
// Returns a dictionary with ok / version / eval / hostReadDelta /
// hostWriteDelta / build / reason. When the app was built without the
// iOS TJS2 library it returns ok=false with a reason instead of crashing.
+ (NSDictionary<NSString *, id> *)tjs2SmokeTest NS_SWIFT_NAME(tjs2SmokeTest());

// Milestone 2a: execute startup.tjs through the official boot chain's first
// native class (Scripts.execStorage). Diagnostic only — commercial startup
// scripts still stop at Initialize.tjs because the KAG system layer is M2b.
// Returns ok / entry / hostReadDelta / execStorageCalls / error.
+ (NSDictionary<NSString *, id> *)tjs2ExecStartup NS_SWIFT_NAME(tjs2ExecStartup());

// Milestone 1b: the Window/Layer scene graph the TJS2 host keeps in memory.
// JSON shape: {"window":{width,height,visible},"droppedOps":N,"layers":[...]}.
// nil when the app was built without TJS2 or the snapshot cannot be built.
+ (nullable NSString *)visualSnapshotJSON NS_SWIFT_NAME(visualSnapshotJSON());

// M3m: keep the TJS2 engine alive after tjs2ExecStartup so the player can
// advance the scenario with taps. Must be turned off (or the engine is
// released) before the package is closed; the engine is per-process state.
// M50：一套运行时跑所有包。默认开——游戏自带的 system/ 与 startup.tjs
// 不参与，剧本/资源仍读游戏包。关掉只在排查「它崩在哪个原生类上」时用。
// M51：error/where → {code, friendly, hint, where, raw}。code 是稳定枚举
// （missing-native-class / no-entry / missing-script / engine-init /
// script-syntax / missing-resource / null-reference / unknown / ok），
// UI 按 code 决定给不给「换个包」的建议，别按 friendly 文案匹配。
+ (NSDictionary<NSString *, id> *)diagnoseError:(nullable NSString *)error
                                          where:(nullable NSString *)where
    NS_SWIFT_NAME(diagnose(error:where:));
+ (void)tjs2SetIgnoreGameSystem:(BOOL)on NS_SWIFT_NAME(tjs2SetIgnoreGameSystem(_:));
+ (BOOL)tjs2IgnoreGameSystem NS_SWIFT_NAME(tjs2IgnoreGameSystem());
// M53：per-game 隔离目录名（当前生效的 key，诊断用）。
+ (NSString *)tjs2GameKey NS_SWIFT_NAME(tjs2GameKey());
+ (void)tjs2SetRetainEngine:(BOOL)on NS_SWIFT_NAME(tjs2SetRetainEngine(_:));

// M3m: one player tap on the KAG playback path. Advances the same retained
// engine (mWait -> onPrimaryClick, mStop/[s] -> processGo) and runs a few
// timer beats so the scene graph is up to date when the caller redraws.
// Returns {"ok":bool,"tap":"ok|1->0|tags=26|st=scenario/title.ks"}.
+ (nullable NSDictionary<NSString *, id> *)tjs2AdvanceTap NS_SWIFT_NAME(tjs2AdvanceTap());

// M194c：带坐标的点击。先让引擎自己的命中判定（标题按钮 / 选项 / 菜单 /
// 立绘点击区）决定点到什么，再走同一条推进路径。坐标是**舞台坐标**
// （1920x1440 那套），不是 UIKit 的点。
+ (BOOL)tjs2TapAtX:(double)x y:(double)y NS_SWIFT_NAME(tjs2Tap(x:y:));

// M38：自动模式的一拍。TJS 侧自己按闸门判断要不要真的推进（不抢玩家点击），
// 这边只负责按帧喂拍。
// ⚠️ 实现早就在 .mm 里（M38 那一节），但一直没写进这个头文件 —— Swift 看不见，
// VisualSceneViewController.swift:117 报
//   type 'GBEngineBridge' has no member 'tjs2AutoTick'
// 这是整个工程唯一的编译错误，也是 macOS runner 恢复后第一次真编上代码才
// 暴露出来的：在此之前所有 Swift 改动都没被编译器看过。
+ (int)tjs2AutoTick NS_SWIFT_NAME(tjs2AutoTick());

// Milestone 1b: run the built-in demo script (pure GalBoxVisual calls, no KAG
// skeleton) and return {"ok":bool,"snapshot":json,"reason":string}. Works even
// when no package is open, so the renderer has real data to draw.
+ (NSDictionary<NSString *, id> *)tjs2VisualDemo NS_SWIFT_NAME(tjs2VisualDemo());

#pragma mark - Audio (milestone: sound)

// Wires the mixer to the open package: every track the script asks for is read
// out of the archive. Called automatically by openPackage; kept public so the
// diagnostics screen can re-arm it after a package change.
+ (void)attachAudioToPackage;

// Pulls the mixed PCM for the given number of 48 kHz stereo frames into
// `buffer` (interleaved float32, `frames * 2` values). Called from the audio
// render thread; cheap and lock-protected. Returns the number of frames
// actually filled (never more than requested, never negative).
+ (NSInteger)renderAudio:(float *)buffer frames:(NSInteger)frames
    NS_SWIFT_NAME(renderAudio(into:frames:));

// Playback state for the debug HUD: bgm / voice / se names, playhead seconds,
// track lengths, last decode error, whether the mixer has a resource loader.
+ (NSDictionary<NSString *, id> *)audioStatus;

// Plays one track straight from the package, bypassing the script. Storage may
// be a bare stem ("bgm10") or an archive path. Diagnostic entry point for
// verifying that a track is audible on device.
+ (BOOL)playAudioStorage:(NSString *)storage
                   volume:(double)volume
                     loop:(BOOL)loop
    NS_SWIFT_NAME(playAudio(storage:volume:loop:));

+ (void)stopAllAudio;
+ (void)setMasterVolume:(double)volume NS_SWIFT_NAME(setMasterVolume(_:));

// Decodes the next scenario line's voice right after a line is shown, so the
// player's tap that reveals the next line does not pay the Vorbis decode on the
// main thread. Called internally by advance/choose; safe to call any time.
+ (void)prefetchNextVoice;

// Current master volume, 0..1.
+ (double)masterVolume;

@end

NS_ASSUME_NONNULL_END
