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

@end

NS_ASSUME_NONNULL_END
