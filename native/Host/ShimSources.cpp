// 由 tools/gen_shim_sources.py 自动生成 —— 不要手改。
// 改骨架请改 native/KAG/src/system/GalBox*.tjs，然后重新生成。
#include "ShimSources.h"

namespace galbox {
namespace host {

static const char kShimSrc0[] = R"GALBOXSHIM(// GalBoxConsts.tjs — 官方 KAG/TJS2 全局常量表（**摘自官方源码**，非 GalBox 自创）
//
// 来源：kirikiri2/src/core/base/ScriptMgnIntf.cpp 的 `TVPInitTJSScript`
//       —— 官方 Kirikiri **不是**用 C++ 宏注册这些常量，而是在引擎初始化时
//       执行这一段 TJS 脚本，把它们声明成全局常量。
// 本文件是该脚本的**逐字副本**（只把 C++ 字符串里的续行符 `\` 去掉、
// 并在每个分组注释前换行以便可读），数值一字未改。
//
// 为什么原样照抄：M2e-2 时 GalBox 自造过其中一小部分，结果**把
// ststStaySrc / ststStayDest 的值弄反了**（官方 StayDest 是 1、StaySrc 是 2），
// 还把 crArrow 自造成了 0（官方是 -2）。这类常量**不猜**，照抄官方。
//
// 覆盖的关键常量（官方脚本直接无前缀引用，所以必须是全局）：
//   边框/更新/鼠标键/IME/Shift 状态、图层类型 lt*、混合模式 om*、
//   绘制面 df*、命中 ht*、转场 stt*/stst*、调试级别 tkdl*、
//   AsyncTrigger 模式 atm*、拉伸 st*、剪贴板 cbfText、视频叠加 vom*、
//   周期事件 per*、声音焦点 sgfm*、文件属性 fa*、鼠标光标 cr*、
//   颜色 cl*（含 clNone 0x1fffffff 与 clAdapt 0x01ffffff）、全部 VK_* 键码
//   （含 Kirikiri 自有的手柄键 VK_PAD*）。
//
// 注意：官方用 `const` 声明 ⇒ 在 TJS2 里是**全局常量**。这里保持原样。
const
/* constants */ 
/* tTVPBorderStyle */ bsNone=0,  bsSingle=1,  bsSizeable=2,  bsDialog=3,  bsToolWindow=4,  bsSizeToolWin=5, 
/* tTVPUpdateType */ utNormal=0,  utEntire =1, 
/* tTVPMouseButton */  mbLeft=0,  mbRight=1,  mbMiddle =2, 
/* tTVPMouseCursorState */ mcsVisible=0, mcsTempHidden=1, mcsHidden=2, 
/* tTVPImeMode */ imDisable=0, imClose=1, imOpen=2, imDontCare=3, imSAlpha=4, imAlpha=5, imHira=6, imSKata=7, imKata=8, imChinese=9, imSHanguel=10, imHanguel=11, 
/* Set of shift state */  ssShift=(1<<0),  ssAlt=(1<<1),  ssCtrl=(1<<2),  ssLeft=(1<<3),  ssRight=(1<<4),  ssMiddle=(1<<5),  ssDouble =(1<<6),  ssRepeat = (1<<7), 
/* TVP_FSF_???? */ fsfFixedPitch=1, fsfSameCharSet=2, fsfNoVertical=4, 	fsfTrueTypeOnly=8, fsfUseFontFace=0x100,  
/* tTVPLayerType */ ltBinder=0, ltCoverRect=1, ltOpaque=1, ltTransparent=2, ltAlpha=2, ltAdditive=3, ltSubtractive=4, ltMultiplicative=5, ltEffect=6, ltFilter=7, ltDodge=8, ltDarken=9, ltLighten=10, ltScreen=11, ltAddAlpha = 12,	ltPsNormal = 13, ltPsAdditive = 14, ltPsSubtractive = 15, ltPsMultiplicative = 16, ltPsScreen = 17, ltPsOverlay = 18, ltPsHardLight = 19, ltPsSoftLight = 20, ltPsColorDodge = 21, ltPsColorDodge5 = 22, ltPsColorBurn = 23, ltPsLighten = 24, ltPsDarken = 25, ltPsDifference = 26, ltPsDifference5 = 27, ltPsExclusion = 28,  
/* tTVPBlendOperationMode */ omPsNormal = ltPsNormal,omPsAdditive = ltPsAdditive,omPsSubtractive = ltPsSubtractive,omPsMultiplicative = ltPsMultiplicative,omPsScreen = ltPsScreen,omPsOverlay = ltPsOverlay,omPsHardLight = ltPsHardLight,omPsSoftLight = ltPsSoftLight,omPsColorDodge = ltPsColorDodge,omPsColorDodge5 = ltPsColorDodge5,omPsColorBurn = ltPsColorBurn,omPsLighten = ltPsLighten,omPsDarken = ltPsDarken,omPsDifference = ltPsDifference,omPsDifference5 = ltPsDifference5,omPsExclusion = ltPsExclusion, 	omAdditive=ltAdditive, omSubtractive=ltSubtractive, omMultiplicative=ltMultiplicative, omDodge=ltDodge, omDarken=ltDarken, omLighten=ltLighten, omScreen=ltScreen, omAddAlpha=ltAddAlpha, omOpaque=ltOpaque, omAlpha=ltAlpha, omAuto = 128, 
/* tTVPDrawFace */ dfBoth=0, dfAlpha = dfBoth, dfAddAlpha = 4, dfMain=1, dfOpaque = dfMain, dfMask=2, dfProvince=3, dfAuto=128, 
/* tTVPHitType */ htMask=0, htProvince=1, 
/* tTVPScrollTransFrom */ sttLeft=0, sttTop=1, sttRight=2, sttBottom=3, 
/* tTVPScrollTransStay */ ststNoStay=0, ststStayDest=1, ststStaySrc=2,  
/* tTVPKAGDebugLevel */ tkdlNone=0, tkdlSimple=1, tkdlVerbose=2,  
/* tTVPAsyncTriggerMode */	atmNormal=0, atmExclusive=1, atmAtIdle=2,  
/* tTVPBBStretchType */ stNearest=0, stFastLinear=1, stLinear=2, stCubic=3, stRefNoClip = 0x10, 
/* tTVPClipboardFormat */ cbfText = 1, 
/* TVP_COMPACT_LEVEL_???? */ clIdle = 5, clDeactivate = 10, clMinimize = 15, clAll = 100, 
/* tTVPVideoOverlayMode Add: T.Imoto */ vomOverlay=0, vomLayer=1, vomMixer=2, 
/* tTVPPeriodEventReason */ perLoop = 0, perPeriod = 1, perPrepare = 2, perSegLoop = 3, 
/* tTVPSoundGlobalFocusMode */ sgfmNeverMute = 0, sgfmMuteOnMinimize = 1, sgfmMuteOnDeactivate = 2,
/* file attributes */ faReadOnly=0x01, faHidden=0x02, faSysFile=0x04, faVolumeID=0x08, faDirectory=0x10, faArchive=0x20, faAnyFile=0x3f,
/* mouse cursor constants */ crDefault = 0x0, crNone = -1, crArrow = -2, crCross = -3, crIBeam = -4, crSize = -5, crSizeNESW = -6, crSizeNS = -7, crSizeNWSE = -8, crSizeWE = -9, crUpArrow = -10, crHourGlass = -11, crDrag = -12, crNoDrop = -13, crHSplit = -14, crVSplit = -15, crMultiDrag = -16, crSQLWait = -17, crNo = -18, crAppStart = -19, crHelp = -20, crHandPoint = -21, crSizeAll = -22, crHBeam = 1,
/* color constants */ clScrollBar = 0x80000000, clBackground = 0x80000001, clActiveCaption = 0x80000002, clInactiveCaption = 0x80000003, clMenu = 0x80000004, clWindow = 0x80000005, clWindowFrame = 0x80000006, clMenuText = 0x80000007, clWindowText = 0x80000008, clCaptionText = 0x80000009, clActiveBorder = 0x8000000a, clInactiveBorder = 0x8000000b, clAppWorkSpace = 0x8000000c, clHighlight = 0x8000000d, clHighlightText = 0x8000000e, clBtnFace = 0x8000000f, clBtnShadow = 0x80000010, clGrayText = 0x80000011, clBtnText = 0x80000012, clInactiveCaptionText = 0x80000013, clBtnHighlight = 0x80000014, cl3DDkShadow = 0x80000015, cl3DLight = 0x80000016, clInfoText = 0x80000017, clInfoBk = 0x80000018, clNone = 0x1fffffff, clAdapt= 0x01ffffff, clPalIdx = 0x3000000, clAlphaMat = 0x4000000,
/* for Menu.trackPopup (see winuser.h) */ tpmLeftButton      = 0x0000, tpmRightButton     = 0x0002, tpmLeftAlign       = 0x0000, tpmCenterAlign     = 0x0004, tpmRightAlign      = 0x0008, tpmTopAlign        = 0x0000, tpmVCenterAlign    = 0x0010, tpmBottomAlign     = 0x0020, tpmHorizontal      = 0x0000, tpmVertical        = 0x0040, tpmNoNotify        = 0x0080, tpmReturnCmd       = 0x0100, tpmRecurse         = 0x0001, tpmHorPosAnimation = 0x0400, tpmHorNegAnimation = 0x0800, tpmVerPosAnimation = 0x1000, tpmVerNegAnimation = 0x2000, tpmNoAnimation     = 0x4000,
/* for Pad.showScrollBars (see Vcl/stdctrls.hpp :: enum TScrollStyle) */ ssNone       = 0, ssHorizontal = 1, ssVertical   = 2, ssBoth       = 3,
/* virtual keycodes */ VK_LBUTTON =0x01, VK_RBUTTON =0x02, VK_CANCEL =0x03, VK_MBUTTON =0x04, VK_BACK =0x08, VK_TAB =0x09, VK_CLEAR =0x0C, VK_RETURN =0x0D, VK_SHIFT =0x10, VK_CONTROL =0x11, VK_MENU =0x12, VK_PAUSE =0x13, VK_CAPITAL =0x14, VK_KANA =0x15, VK_HANGEUL =0x15, VK_HANGUL =0x15, VK_JUNJA =0x17, VK_FINAL =0x18, VK_HANJA =0x19, VK_KANJI =0x19, VK_ESCAPE =0x1B, VK_CONVERT =0x1C, VK_NONCONVERT =0x1D, VK_ACCEPT =0x1E, VK_MODECHANGE =0x1F, VK_SPACE =0x20, VK_PRIOR =0x21, VK_NEXT =0x22, VK_END =0x23, VK_HOME =0x24, VK_LEFT =0x25, VK_UP =0x26, VK_RIGHT =0x27, VK_DOWN =0x28, VK_SELECT =0x29, VK_PRINT =0x2A, VK_EXECUTE =0x2B, VK_SNAPSHOT =0x2C, VK_INSERT =0x2D, VK_DELETE =0x2E, VK_HELP =0x2F, VK_0 =0x30, VK_1 =0x31, VK_2 =0x32, VK_3 =0x33, VK_4 =0x34, VK_5 =0x35, VK_6 =0x36, VK_7 =0x37, VK_8 =0x38, VK_9 =0x39, VK_A =0x41, VK_B =0x42, VK_C =0x43, VK_D =0x44, VK_E =0x45, VK_F =0x46, VK_G =0x47, VK_H =0x48, VK_I =0x49, VK_J =0x4A, VK_K =0x4B, VK_L =0x4C, VK_M =0x4D, VK_N =0x4E, VK_O =0x4F, VK_P =0x50, VK_Q =0x51, VK_R =0x52, VK_S =0x53, VK_T =0x54, VK_U =0x55, VK_V =0x56, VK_W =0x57, VK_X =0x58, VK_Y =0x59, VK_Z =0x5A, VK_LWIN =0x5B, VK_RWIN =0x5C, VK_APPS =0x5D, VK_NUMPAD0 =0x60, VK_NUMPAD1 =0x61, VK_NUMPAD2 =0x62, VK_NUMPAD3 =0x63, VK_NUMPAD4 =0x64, VK_NUMPAD5 =0x65, VK_NUMPAD6 =0x66, VK_NUMPAD7 =0x67, VK_NUMPAD8 =0x68, VK_NUMPAD9 =0x69, VK_MULTIPLY =0x6A, VK_ADD =0x6B, VK_SEPARATOR =0x6C, VK_SUBTRACT =0x6D, VK_DECIMAL =0x6E, VK_DIVIDE =0x6F, VK_F1 =0x70, VK_F2 =0x71, VK_F3 =0x72, VK_F4 =0x73, VK_F5 =0x74, VK_F6 =0x75, VK_F7 =0x76, VK_F8 =0x77, VK_F9 =0x78, VK_F10 =0x79, VK_F11 =0x7A, VK_F12 =0x7B, VK_F13 =0x7C, VK_F14 =0x7D, VK_F15 =0x7E, VK_F16 =0x7F, VK_F17 =0x80, VK_F18 =0x81, VK_F19 =0x82, VK_F20 =0x83, VK_F21 =0x84, VK_F22 =0x85, VK_F23 =0x86, VK_F24 =0x87, VK_NUMLOCK =0x90, VK_SCROLL =0x91, VK_LSHIFT =0xA0, VK_RSHIFT =0xA1, VK_LCONTROL =0xA2, VK_RCONTROL =0xA3, VK_LMENU =0xA4, VK_RMENU =0xA5,
/* VK_PADXXXX are KIRIKIRI specific */ VK_PADLEFT =0x1B5, VK_PADUP =0x1B6, VK_PADRIGHT =0x1B7, VK_PADDOWN =0x1B8, VK_PAD1 =0x1C0, VK_PAD2 =0x1C1, VK_PAD3 =0x1C2, VK_PAD4 =0x1C3, VK_PAD5 =0x1C4, VK_PAD6 =0x1C5, VK_PAD7 =0x1C6, VK_PAD8 =0x1C7, VK_PAD9 =0x1C8, VK_PAD10 =0x1C9, VK_PADANY = 0x1DF, VK_PROCESSKEY =0xE5, VK_ATTN =0xF6, VK_CRSEL =0xF7, VK_EXSEL =0xF8, VK_EREOF =0xF9, VK_PLAY =0xFA, VK_ZOOM =0xFB, VK_NONAME =0xFC, VK_PA1 =0xFD, VK_OEM_CLEAR =0xFE,
/* graphic cache system */ gcsAuto=-1,
/* image 'mode' tag (mainly is generated by image format converter) constants */ imageTagLayerType = %[opaque		:%[type:ltOpaque			],rect		:%[type:ltOpaque			],alpha		:%[type:ltAlpha				],transparent	:%[type:ltAlpha				],addalpha	:%[type:ltAddAlpha			],add			:%[type:ltAdditive			],sub			:%[type:ltSubtractive		],mul			:%[type:ltMultiplicative	],dodge		:%[type:ltDodge				],darken		:%[type:ltDarken			],lighten		:%[type:ltLighten			],screen		:%[type:ltScreen			],psnormal	:%[type:ltPsNormal			],psadd		:%[type:ltPsAdditive		],pssub		:%[type:ltPsSubtractive		],psmul		:%[type:ltPsMultiplicative	],psscreen	:%[type:ltPsScreen			],psoverlay	:%[type:ltPsOverlay			],pshlight	:%[type:ltPsHardLight		],psslight	:%[type:ltPsSoftLight		],psdodge		:%[type:ltPsColorDodge		],psdodge5	:%[type:ltPsColorDodge5		],psburn		:%[type:ltPsColorBurn		],pslighten	:%[type:ltPsLighten			],psdarken	:%[type:ltPsDarken			],psdiff		:%[type:ltPsDifference		],psdiff5		:%[type:ltPsDifference5		],psexcl		:%[type:ltPsExclusion		],],
/* draw thread num */ dtnAuto=0;
)GALBOXSHIM";

static const char kShimSrc1[] = R"GALBOXSHIM(// GalBoxFont.tjs — GalBox 自写的 `Font` 骨架（**非官方**，Milestone 2e-10）
//
// 官方 `Font` 是 kirikiri2 核心里的原生类（FontIntf.cpp，绑 GDI/DirectWrite），
// 由 `Layer.font` 这样的原生属性返回。KAG 官方 AnimationLayer.tjs:343 在
// 构造动画图层时第一句就是：
//     Anim_defaultFontInfo.face   = font.face;
//     Anim_defaultFontInfo.height = font.height;
// run 44047626865（M2e-9）实测的下一缺口正是：
//     Member "font" does not exist @ AnimationLayer.tjs:343
//
// 逐条统计官方 20 个系统脚本对 font 的用法，只有下面这些成员：
//   可写属性：face / height / angle / italic / bold
//   方法：getTextWidth(str) / getTextHeight(str) / doUserSelect(...) /
//         mapPrerenderedFont(storage)
// （脚本里出现的 `substring` 是 String 的，不是 Font 的 —— 别误加。）
//
// 骨架只存属性、按字宽粗算文本尺寸，不真测量字形、不弹字体对话框。
// 官方 Layer 的 `font` 属性由 LayerIntf.cpp 提供；这里给 GalBoxLayer.tjs
// 的 Layer 骨架加一个同名只读属性，实例在 Layer 构造时创建。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：不要用 `...` 变参定义，也不要把 `invalidate`
// 之类对象关键字当函数名 —— 任何一个都会让整个 shim 语法错误、连带类装不上。

class Font
{
	var face = "";
	var height = 0;
	var angle = 0;
	var italic = false;
	var bold = false;

	function Font()
	{
	}

	// 没有字形度量，按「每字一个 height」粗算；只为让布局脚本不除零/不死循环。
	function getTextWidth(text)
	{
		var n = 0;
		if(text !== void) n = text.length;
		var h = height;
		if(h < 0) h = -h;
		if(h < 1) h = 24;
		return n * h;
	}

	function getTextHeight(text)
	{
		var h = height;
		if(h < 0) h = -h;
		if(h < 1) h = 24;
		return h;
	}

	function doUserSelect()
	{
		// 官方返回 bool 表示用户是否选了字体；没有 GUI，一律返回「没选」。
		return false;
	}

	function mapPrerenderedFont(storage)
	{
		// 官方按 storage 注册预渲染字体；骨架不渲染，留空操作。
	}
}
)GALBOXSHIM";

static const char kShimSrc2[] = R"GALBOXSHIM(// GalBoxLayer.tjs — GalBox 自写的 `Layer` 骨架（**非官方**，Milestone 2e-2）
//
// 官方 `Layer` 是 kirikiri2/src/core/visual/LayerIntf.cpp 里的**原生类**
// （293 KB，绑死 Windows 的 tp_stub，无法直接移植）。而 KAG 的 20 个系统脚本里
// 有 18 个写着 `extends Layer`，没有 Layer 就一个都跑不起来 —— run #34 已经把
// 根因钉死在 `KAGLayer.tjs:87` 的 `Member "Layer" does not exist`。
//
// 本文件是**过渡骨架**：纯 TJS2 脚本，只提供让 `class KAGLayer extends Layer`
// 能成立所需的成员占位，从而把「接下来还缺哪个原生成员」一条条逼出来。
// 它**不渲染、不解码图片、不做转场**，离能显示画面还差得很远。
//
// 为什么用脚本而不是原生类：TJS2 里脚本类的继承由引擎自己实现（super proxy），
// 而原生类被脚本继承时，`super.<ctor>()` 会在**脚本实例**上取原生实例 ——
// 那条路径需要另外一套原生实例注册机制。先用脚本骨架把缺口清单逼出来，
// 等清单齐了再决定哪些成员值得做成真正的原生类。
//
// 数值来源：
//   clNone / clAdapt 取自官方 LayerIntf.cpp 的注释
//     0x1fffffff = clNone （不应用颜色键 / 用图像 alpha）
//     0x01ffffff = clAdapt（自适应颜色键）
//   stt* / stst* 是转场方向与停留方式的枚举，官方定义在原生层内部；
//   这里给占位值，因为当前不做转场渲染。

// 颜色键(clNone/clAdapt)与转场枚举(stt*/stst*)**不再在这里自造** ——
// 官方常量表 native/KAG/src/system/GalBoxConsts.tjs 逐字提供了它们
// （M2e-2 时这里自造过，而且把 ststStaySrc / ststStayDest 的值**弄反了**：
//  官方是 StayDest=1、StaySrc=2）。官方常量表用的是 TJS2 的 `const`，
// 与本文件的 `global.xxx =` 同名会冲突，所以只能留一份。

// ---------------------------------------------------------------- Layer 本体
class Layer
{
	// M129：这些几何/可见性成员必须做成 **property**，不能是 `var`。
	// KAGEX 的 AnimationLayer（以及 MessageLayer 等）用
	//     property visible { getter(){ return super.visible; } setter(v){ super.visible=v; } }
	// 覆写它们，而本引擎的脚本类 super 代理**取不到父类用 `var` 声明的成员**
	//（M2e-33 记录的已知缺口）—— super.visible 拿到 void，再被当对象用就是
	// 「Cannot convert the variable type ((void) to Object)」，整条 react 链断在
	// 这里。改成 property 之后 super 代理能解析到。
	var _gbVisible = true;
	property visible
	{
		getter { return _gbVisible; }
		setter(v) { _gbVisible = v; }
	}
	var left = 0;
	var top = 0;
	var width = 0;
	var height = 0;
	var _gbOpacity = 255;
	property opacity
	{
		getter { return _gbOpacity; }
		setter(v) { _gbOpacity = v; }
	}
	var absolute = 0;
	// M129g：官方 KAGLayer 的 absoluteOrderMode（「这一层的 left/top 是窗口
	// 绝对坐标还是相对父层」）。MessageLayer.internalAssign 在 [backlay] 里读它，
	// 缺了就抛 Member "absoluteOrderMode" does not exist ⇒ scenemode.ks 第 23 行
	// 直接报成「致命的なエラー」，整条 UI 链（syspage/uiload）全断。
	// 语义跟 absolute 同源：默认 0（相对），赋值 1 才走绝对。
	var absoluteOrderMode = 0;
	var type = 0;
	// M92: 真包 MainWindow.tjs 读 layer.drawDevice（官方 Layer 的可投影对象）
	var drawDevice = 0;   // void 不会建成成员
	var drawDeviceScreen = 0;

	// M2E57_BEGIN —— NONODEVISIBLE 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的 nodeVisible：图层节点自身是否可见（与 KAG 的
	// visible 属性是两回事，后者还可能被 AnimationLayer 的 property 覆写挡住）。
	// 官方 MainWindow.tjs:4105/4143/4181 在行/页点击等待里读
	// `current.nodeVisible`（current 是 MessageLayer 实例，继承链
	// MessageLayer → KAGLayer → 本 Layer 骨架）；run 46344288606 的尸检
	// 重放 l 路径实测 `Member "nodeVisible" does not exist`。
	// 骨架不做节点树，只给一个可读占位 true（当前不做隐藏层的告警 dm）。
	var nodeVisible = true;
	// M2E57_END

	// M1（⑧ 第 1 步）：可视化场景图身份。平台侧拿 _gid 建一一对应的视图对象；
	// 这一层只记几何与绘制指令，不做像素合成（渲染留给 M1b）。
	// 用 `!== void` 兜底：宿主未注册 GalBoxVisual 时（例如只装骨架的单元夹具）
	// 骨架必须仍能跑，否则 M2e 的一批负向对照会连带失真。
	var _gid = -1;
	var _parId = -1;
	// M4t：显式可见性开关。官方 AnimationLayer 用
	// `property visible { getter(){ return super.visible; } }`（**只读**）覆写了
	// visible —— 在它身上 `visible = true` 直接抛异常。立绘要在 loadImages 之后
	// 露出来，只能走这条路。
	var _forceVis = 0;   // 单下划线：TJS2 的 `__` 是**按类隔离**的私有成员，

	function forceVisible(v)
	{
		// M269：`forceVisible(0)` 以前**收不掉层**。`_syncVisual` 的判定是
		// `_forceVis==1 ? 1 : (typeof _gbVisible=="Integer" ? _gbVisible : !visible)`，
		// 所以 `_forceVis=0` 只是「不强制」，落到基类 `visible`（true）⇒
		// 可见性仍然是 1。立绘换装/换角色时「把余下的旧槽收起来」因此全是
		// 空动作：上一套衣服（寝間着）和上一张脸一直留在屏幕上。
		// 显式两个方向都写成后备成员，收就是真收。
		_forceVis = v ? 1 : 0;
		_gbVisible = v ? 1 : 0;
		_syncVisual();
	}

	function _syncVisual()
	{
		// M122：把「具名图层」登记进父窗口的 names 字典。
		// 官方 Kirikiri 的 Layer.name 是原生成员，登记由原生侧做；这边没有原生
		// 侧，只能每次同步时按当前 name 补登记 —— 真包大量使用
		// `kag.current.names.xxx` / EventProxyLayer，缺这份注册表会让
		// UILoader 之后的 AfterInit 直接抛「レイヤ xxxがありません」。
		try {
			if (window !== void && window !== null && window.names !== void) {
				var nm = "";
				try { nm = name; } catch (e2) { nm = ""; }
				if (nm !== void && nm !== null && nm != "") window.names[nm] = this;
			}
		} catch (e0) {}
		if (GalBoxVisual === void) return;
		if (_gid < 0) return;
		// visible 的读必须包 try：官方 AnimationLayer.tjs:1206 用
		// `property visible { getter(){ return super.visible; } }` 覆写了它，
		// 而脚本类的 super 代理取不到父类用 `var` 声明的成员（M2e-33 同型的
		// 已知缺口）。M1 这一层只是记录数据，不能因为「读一眼可见性」就把
		// 整条官方启动链顶死（首轮 CI 46262643941 就是这么红的）。
		var vis = 1;
		try {
			if (_forceVis == 1) vis = 1;
			else if (typeof _gbVisible == "Integer") vis = _gbVisible ? 1 : 0;
			else if (!visible) vis = 0;
		} catch (e) {
			vis = 1;
		}
		// M129：**不要读 `opacity` 属性**。基类构造里第一次 _syncVisual 时，
		// 成员初始化还没跑完，`_gbOpacity` 是 void ⇒ 取整成 0 ⇒ 整个场景图
		// 里每一层都被记成「不透明度 0、不可见」。之后游戏只改几何、不碰
		// opacity 的那些层（标题按钮、消息层…）就永远停在 0/0：
		// 真包已经画出「开始游戏」，快照里却是 textVisibleOps=0。
		// 直接读后备成员，并在拿到非数值时按原生默认 255 处理。
		var op = 255;
		try {
			if (typeof _gbOpacity == "Integer" || typeof _gbOpacity == "Real")
				op = _gbOpacity;
		} catch (e2) {
			op = 255;
		}
		GalBoxVisual.setLayer(_gid, _parId, left, top, width, height, op, vis);
	}

	// M2E14_BEGIN —— M2e-14 负向对照（NOHITTYPE）按此标记整段删除
	// 官方 LayerIntf.cpp 的**命中测试面**：hitType + hitThreshold。
	// GraphicLayer.tjs:337-338 里 BaseLayer 构造连着写这两行：
	//     hitType = htMask;  hitThreshold = 0;
	// 其他子类还会**跨对象**写（MessageLayer.tjs:528 `lineLayer.hitType = htMask;`），
	// 说明它必须是实例成员而不是全局变量，否则所有图层会共用一个值。
	//
	// hitType = htMask 用的是官方常量表（M2e-4）里的 tTVPHitType：htMask=0 /
	// htProvince=1。这里刻意写常量名而不是 0 —— 常量表一旦回归，这一行会立刻
	// 报错，比只写裸数字多一层自检。
	var hitType = htMask;
	// M2E14_THRESHOLD_BEGIN —— NOHITTHRESHOLD 负向对照只删这一行
	// hitThreshold 与 hitType 不同：ButtonLayer.tjs:53 有 `hitThreshold = src.hitThreshold;`
	// ——它是**被读的**。所以不能留 void，必须给官方默认值 0（0 = 全域不透明；
	// 256 = 完全透过鼠标消息，见 AnimationLayer.tjs:1186）。
	var hitThreshold = 0;
	// M2E14_THRESHOLD_END
	// M2E14_END

	// M2E15_BEGIN —— M2e-15 负向对照（NOIMAGESIZE）按此标记整段删除
	// 官方 LayerIntf.cpp 的**图像面**：imageWidth/imageHeight 是原生属性，
	// setImageSize() 写它们，setSizeToImageSize() 再把图层尺寸对齐到图像尺寸。
	//
	// MainWindow.tjs:348-353 建表/裏两张背景层时连着调这几个方法：
	//     fore.base.setImageSize(scWidth, scHeight);
	//     fore.base.setSizeToImageSize();
	// 两者是**两个不同的概念**，不能合并成一个：图像尺寸是源图缓冲的大小，
	// 图层尺寸是显示框的大小（KAG 会先在图像里画，再按图层框裁切/缩放）。
	// 这里不做渲染，所以只把两个尺寸各自存住，让脚本层的算术自洽。
	//
	// 为什么要给真值 0 而不是留 void：KAGLayer.tjs:334-335 的 store() 会
	// `dic.imageWidth = imageWidth;` 原样拷走 —— void 会被一路带进
	// restore() 的 setImageSize(dic.imageWidth, dic.imageHeight)，之后
	// width/height 就算出 NaN 级污染，且不会报错（静默错）。
	var imageWidth = 0;
	// M196：链接顺序号。UILoader._reorder 里读 `links[i].object.order`，
	// 把点选链接按顺序重新编号（第一个非空 obj 的 order 作为基准，后续
	// 逐项覆写）。官方 Layer 是原生成员，骨架缺它 ⇒ react.tjs 一进
	// quickmenu 就抛 `Member "order" does not exist`，整条 UI 装配降级。
	var order = 0;
	// M195：记住本层当前图像的来源 storage，assignImages 要用它把同一张图
	// 复制到目标层（官方 assignImages 是共享图像面，我们没有共享内存，
	// 用「按同一 storage 再解一次」等价实现）。
	var __imageStorage = "";
	// M3e：真图像记账（loadImages 现在真的解码并 setImageSize）
	var __gbLiLog = 0;
	var __imageLoads = 0;
	var __imageFails = 0;
	var __imageErr = "";
	var imageHeight = 0;

	function setImageSize(w, h)
	{
		imageWidth = w;
		imageHeight = h;
		_syncVisual();
	}

	// M2E15_SIZETO_BEGIN —— NOSIZETOIMAGESIZE 负向对照只删这一个方法
	// 官方语义：把图层尺寸直接对齐到图像尺寸（不含 imageLeft/imageTop 偏移）。
	function setSizeToImageSize()
	{
		width = imageWidth;
		height = imageHeight;
		_syncVisual();
	}
	// M2E15_SIZETO_END
	// M2E15_END

	// M2E16_FACE_BEGIN —— NODRAWFACE 负向对照只删这一个成员
	// 官方 LayerIntf.cpp 的**绘制面**成员 face（tTVPDrawFace）。
	// GraphicLayer.tjs:422 在 clearImage() 里 `face = dfAlpha;`，紧接着
	// 423 行 fillRect()。这条路径由 MainWindow.tjs:356 的
	// `fore.base.freeImage()` → AnimationLayer.freeImage() → clearImage() 走到。
	//
	// 用法统计：**25 处赋值 / 1 处读取**。唯一的读是 KAGLayer.tjs:376
	// `var lastface = face, lastha = holdAlpha;`（fillOperateRect 里存档-恢复），
	// 所以它跟 hitThreshold 同型：主要被写，但**必须给真值**，
	// 否则恢复回去的是 void，后续 `face = lastface` 就把 void 写回绘制面。
	//
	// 初值取 dfAuto(128) 的依据在官方脚本里：AnimationLayer.tjs:369-372 的
	// clearImage() 是 `face = dfAlpha; fillRect(...); type = ltOpaque; face = dfAuto;`
	// —— 画完就**回到 dfAuto**，说明 dfAuto 才是常态默认值（不是 dfAlpha）。
	var face = dfAuto;
	// M2E16_FACE_END

	// M2E16_FILLRECT_BEGIN —— NOFILLRECT 负向对照只删这一个方法
	// 官方 Layer 的绘制入口。全项目 13 处调用，5 个参数
	// (left, top, width, height, color)，另有一个可选的合成模式。
	// 骨架不渲染，所以这里只提供一个可被调用的空实现；参数名照官方签名写，
	// 便于以后接真绘制时一眼对得上。
	function fillRect(l, t, w, h, color, mode)
	{
		if (GalBoxVisual === void) return;
		if (_gid < 0) return;
		// M4r：KAG 拿「全幅 fillRect 透明」当清屏 —— MessageLayer.tjs:973
		// 每行开头 `ll.fillRect(0, 0, lliw, llih, 0)`。宿主侧 ops 是累积的，
		// 全幅填充不丢旧 op，每拍重绘就往同一层再堆一份，64 条上限一到开始
		// 吞字（实测 60 字只上屏 52 条，且坐标在 (4,12)…(532,12) 反复）。
		if(w >= imageWidth && h >= imageHeight && imageWidth > 0 && imageHeight > 0)
			GalBoxVisual.clearOps(_gid);
		GalBoxVisual.fillRect(_gid, l, t, w, h, color, 255);
	}
	// M2E16_FILLRECT_END

	// M2E64_BEGIN —— NOCOPYRECT 负向对照按此标记整段删除
	// M3b 实测（run 46364628928 的 REALPLAY）：`l` → `system/LineBreak.asd` 的
	// 宏展开后落到 `@copy …`，官方 handler 调的是 Layer 的原生 `copyRect`：
	//     copyRect(dx, dy, src, sx, sy, sw, sh)     (AnimationLayer.tjs:691/1119)
	// 骨架不做像素合成，只把调用收下来（源/目标矩形进 GalBoxVisual 的快照）。
	// 参数给默认值：官方也有 7 参调用形态（无 opa）。
	function copyRect(dx, dy, src, sx, sy, sw, sh, opa = 255)
	{
		if (GalBoxVisual === void) return;
		if (_gid < 0) return;
		try { GalBoxVisual.copyRect(_gid, dx, dy, sx, sy, sw, sh); } catch(e) {}
	}
	// M2E64_END

	// M3l_BEGIN —— NOOPERATERECT 负向对照按此标记整段删除
	// 真实 first.ks 第 23 行是 `[r]`（改行）。此前从未执行到 —— 一直停在
	// 开头的 `[s]`。打开 headless 自动推进后第一次撞上：
	//   MessageLayer.reline → processReturn → `operateRect(...)`（MessageLayer.tjs:991）
	// `operateRect` 在整个 KAG 脚本里**没有任何定义**，它是官方 LayerIntf.cpp
	// 的原生静态方法（Layer_operateRect），同时也是 KAGLayer.tjs:392
	// `global.Layer.operateRect(...)` 的静态调用目标。签名：
	//   operateRect(dx, dy, dst, sx, sy, sw, sh, mode = 0, opacity = 255)
	// 骨架不合成像素，只收下矩形搬运请求（几何进 GalBoxVisual 快照）。
	var __opRectCalls = 0;
	function operateRect(dx, dy, dst, sx = 0, sy = 0, sw = 0, sh = 0, mode = 0, opa = 255)
	{
		// 宿主目前没有像素合成面（GalBoxVisual 只有 fillRect/drawText/图像），
		// 这里只记账、不改状态，保证 reline/描边路径不抛。
		__opRectCalls++;
		return 0;
	}
	// M3l_END

	// M2E17_BEGIN —— NOCURSOR 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**光标面**成员 cursor（tTVPCursorType）。
	// 官方 GraphicLayer.tjs:56 定义 setDefaultCursor(c) { cursor = defaultCursor = c; }
	// —— `cursor` 是全脚本里**没有任何 var 声明**的那个（GraphicLayer.tjs:13 的
	// `var cursor;` 属于上面的 ProvinceContext，不是 GraphicLayer，别误判成已声明）。
	// MainWindow.tjs:359-360 给表/裏两张背景层各调一次 setDefaultCursor，
	// 所以这一句是启动链必经之路。
	//
	// 用法统计：**19 处赋值 / 4 处读取**。读里有两处是真读值、不是读 defaultCursor：
	//   GraphicLayer.tjs:138  `tmp = src.cursor; src.cursor = cursor;`（comp 图层互换）
	//   MessageLayer.tjs:2208 `if(cursor == window.cursorPointed) cursor = crDefault;`
	// 第二处是**比较** —— 留 void 就变成 `void == 0` 的假值语义，永远进不了分支，
	// 且不报错。所以必须给真值。
	//
	// 初值取 crDefault(0) 的依据在官方脚本里：GraphicLayer.tjs:31
	// `var defaultCursor = crDefault;`（注释「デフォルトのカーソル」），
	// 而 setDefaultCursor 把 cursor 与 defaultCursor 写成同一个值 ——
	// 没设过默认光标时，cursor 就应该是 defaultCursor 的初值。
	// cr* 常量族来自官方常量表 GalBoxConsts.tjs:46（M2e-4），不在这里自造。
	var cursor = crDefault;
	// M2E17_END

	// M2E18_BEGIN —— NONAME 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**图层名**属性 name（字符串）。
	// HistoryLayer.tjs:110 构造时 `name = "メッセージ履歴レイヤ";`。
	// 必须是实例成员（官方 GraphicLayer/MessageLayer 会互换两张图层的 name），
	// 且默认是空串而不是 void。
	var name = "";
	// M2E18_END

	// M2E19_BEGIN —— NOFOCUSABLE 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**焦点接收面**成员 focusable（bool）。
	// M2e-18 补上 name 后启动链正好停在 HistoryLayer.tjs:130 的
	// `focusable = true;`（HistoryLayer 构造末尾，紧接着 132 行 cursor）。
	//
	// 用法统计：**16 处赋值 / 2 处真读**。两处读都是静默错的来源：
	//   MessageLayer.tjs:2316 `if(!focusable || (!numLinks && !hasClick()))`
	//     —— 留 void 时 !void 为真，会无条件走 fallback，键盘导航全废且不报错；
	//   MessageLayer.tjs:2605 `focusable = src.focusable;`（comp 图层复制）
	//     —— 跨对象读 ⇒ 必须是实例成员，做成全局会让两张图层串值。
	//
	// 初值取 false 的依据在官方脚本自己：HistoryLayer.tjs:10（LButtonLayer 构造）
	// 和 MessageLayer.tjs:595（clear 路径）都写 `focusable = false;`
	// （注释「フォーカスは受け取らない」），只有明确需要焦点时才设 true。
	var focusable = false;
	// M2E19_END

	// M2E20_BEGIN —— NOSIZE 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**显示尺寸设置**方法 setSize(w, h)。
	// M2e-19 补上 focusable 后启动链停在 AnimationLayer.tjs:367 的
	// `setSize(32, 32);` —— clearImage() 里第一步就把图层缩到 32x32。
	//
	// 它与骨架已有的 setPos / setSizeToImageSize 是三件不同的事：
	//   setPos(l,t,w,h)        写 left/top/width/height（位置+尺寸一起）
	//   setSize(w,h)           只写 width/height（显示框大小，不动位置）
	//   setSizeToImageSize()   把 width/height 对齐到 imageWidth/imageHeight
	// 官方 ButtonLayer.tjs:323 / EditLayer.tjs:696 都覆写 setSize 并调
	// `super.setSize(w, h)` ⇒ 基类必须真写 width/height，不能留空壳。
	// KAGLayer.tjs:374 / MessageLayer.tjs:505,513 也直接调用它，
	// 之后脚本会读回 width/height 做布局算术 —— 空壳会静默算出 0。
	function setSize(w, h)
	{
		width = w;
		height = h;
		// M4r：**纯文字层的版面宽 = 显示尺寸**。官方 MessageLayer 用 imageWidth
		// 算折行边界（MessageLayer.tjs:724 `relinexpos = imageWidth - marginR -
		// marginRCh * _fontSize`），而消息层没有图，imageWidth 一直是 0 →
		// relinexpos 变 NaN → `x >= NaN` 恒 false → 一行 60 字全摊到屏幕外、
		// 永不折行（实测 52 个 glyph 只有 1 个 y）。有图的层不受影响（图幅优先）。
		// 比较本身要包 try：KAGEX 的 setSize 有时被塞进来的是对象
		//（`layer.setSize(w, h)` 里 w/h 来自别的成员），一旦 imageWidth 被
		// 某个子类实现成对象，`<=` 会抛「Cannot convert the variable type
		// (object) to int」把整条链顶死（M129 真包实测）。
		try { if(imageWidth <= 0) imageWidth = w; } catch (e) { imageWidth = w; }
		try { if(imageHeight <= 0) imageHeight = h; } catch (e) { imageHeight = h; }
		_syncVisual();
	}
	// M2E20_END

	// M2E21_BEGIN —— NOIMAGEMODIFIED 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**图像脏标记**成员 imageModified（bool）。
	// M2e-20 补上 setSize 后启动链停在 MessageLayer.tjs:493 的
	// `imageModified = true;`（MessageLayer 构造，紧接 name/id 赋值之后）。
	//
	// 全库 6 处出现，全在 MessageLayer.tjs，无 var 声明 ⇒ 原生 Layer 成员。
	// 唯一真读点 MessageLayer.tjs:562 `if(imageModified)`（clear() 里判断
	// 要不要重绘图像），591 再写回 false。留 void 会让 if 恒假、跳过重绘，
	// 且不抛异常（静默错）。
	//
	// 初值取 true：构造 493 一进来就置 true，语义"新建层的图像待重绘"；
	// 与 type/face 等一样是常态位，不是无值。
	var imageModified = true;
	// M2E21_END

	// M2E22_BEGIN —— NOCOLORRECT 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**颜色矩形填充**方法 colorRect(l, t, w, h, color, mode)。
	// M2e-21 补上 imageModified 后启动链停在 MessageLayer.tjs:587 的
	// `colorRect(0, 0, imageWidth, imageHeight, 0);`（clear() 里清完图像后
	// 再把整块区域填回底色，mode 省略 ⇒ 允许 5 参调用，TJS2 兼容层已验证）。
	//
	// 全库 33 处调用（ButtonLayer/CheckBoxLayer/EditLayer/MessageLayer/
	// AnimationLayer/YesNoDialog 等），全部无声明 ⇒ 原生 Layer 成员。
	// 与 fillRect(M2e-16) 的分工：fillRect 是覆盖式填色，colorRect 带合成
	// 模式参数（mode 省略时保留目标 alpha，常用于叠色/画边框）。
	// M3 真渲染前先做空壳（同 fillRect 模式），调用面先通。
	function colorRect(l, t, w, h, color, mode)
	{
		if (GalBoxVisual === void) return;
		if (_gid < 0) return;
		GalBoxVisual.fillRect(_gid, l, t, w, h, color, 255);
	}
	// M2E22_END

	// M2E23_BEGIN —— NOSHOWPARENTHINT 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**父层提示开关**成员 showParentHint（bool）。
	// M2e-22 补上 colorRect 后启动链停在 MessageLayer.tjs:1987 的
	// `showParentHint = false;`（link 隐藏路径，隐藏自己时不再让父层给提示）。
	//
	// 全库 6 处全是赋值、零读点（GraphicLayer.tjs 159/234/267/278 写 true，
	// MessageLayer.tjs 1987 写 false、2093 写 true）⇒ 当前启动链里 void 也够。
	// 但取官方原生默认值 true：它控制"鼠标悬停时是否显示父层的 hint 文本"，
	// 消息层默认继承父层提示是 Kirikiri 的既定行为；万一未来加读点，
	// true 是语义正确的初值，void 会让读点静默变成"不可聚焦/不显示"。
	var showParentHint = true;
	// M2E23_END

	// M2E24_BEGIN —— NOCURSORX 负向对照按此标记整段删除（cursorX/cursorY 成对）
	// 官方 LayerIntf.cpp 的**层内鼠标坐标**成员 cursorX / cursorY。
	// M2e-23 补上 showParentHint 后启动链停在 MessageLayer.tjs:607 的
	// `lastMouseX = cursorX;`（clear() 里记录当前鼠标位置，608 紧跟 cursorY）。
	//
	// 全库 10 处出现（cursorX/cursorY 永远成对），有写也有**跨对象读**：
	//   写  MessageLayer.tjs:2297/2298 `cursorX = x; cursorY = y;`（鼠标事件）
	//   读  MessageLayer.tjs:607/608、1671/1672（本层记录 lastMouseX/Y）
	//       MessageLayer.tjs:2192/2193 `parent.cursorX`（读父层）
	//       MainWindow.tjs:4006/4007 `pl.cursorX`（读任意层）
	// ⇒ 必须是实例数值成员：做成全局会让"每层的鼠标坐标"串成一份；
	//   留 void 会被赋值合法化后读到 void，lastMouseX 变 void 静默扩散。
	// 初值 0 = 原生默认（鼠标尚未进入层内时的坐标原点）。
	var cursorX = 0;
	var cursorY = 0;
	// M2E24_END

	var imageLeft = 0;
	var imageTop = 0;
	var isPrimary = false;
	var parent;
	var window;

	// M2E10_FONT_BEGIN —— M2e-10 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的 `font` 是原生属性，返回 Font 实例。
	// KAGEX 的「具名子层注册表」。官方 LayerIntf 里它是原生成员；这边做成
	// 带 getter 的属性，**第一次读的时候**才把 UI 替身补进去。
	//
	// 为什么不能像 M128 那样在构造里塞：KAGEX 的每个图层子类都会在自己的
	// 构造里重新 `names = new Dictionary()`（反汇编 MessageLayer 构造
	// 0x254-0x264 就是 `new Dictionary()` → `spds names`），构造期塞的东西
	// 一律被覆盖。改到读的时候兜，才盖得住。
	var _gbNames = null;
	// AnimationLayer.tjs:343 构造时读 font.face / font.height。
	var font;

	function initFont()
	{
		font = new Font();
	}
	// M2E10_FONT_END

	property names
	{
		getter
		{
			try {
				if (global.__gbNameGetN === void) global.__gbNameGetN = 0;
				global.__gbNameGetN = global.__gbNameGetN + 1;
				if (global.__gbNameGetN <= 3) System.inform("gbname get " + global.__gbNameGetN);
			} catch (eX) { }
			var d = _gbNames;
			if (d === void || d === null) {
				d = %[];
				_gbNames = d;
			}
			// 空字典 = 还没人往里注册 → 补一批「存在但不可见」的层。
			// EventProxyLayer 的字节码是 `owner.names[tag]; if (=== void) throw`，
			// 有了这批替身它就不会抛，快捷菜单能建出来（点不动，但启动链继续）。
			var empty = 0;
			try { empty = (d.count == 0) ? 1 : 0; } catch (e0) { empty = 0; }
			if (empty == 1) {
				var busy = 0;
				try { busy = global.__gbUiFilling; } catch (e1) { busy = 0; }
				if (busy == 0 && global.__gbFillNames !== void) {
					global.__gbUiFilling = 1;
					try { global.__gbFillNames(d, window); } catch (e2) { }
					global.__gbUiFilling = 0;
				}
			}
			return d;
		}
		setter(v)
		{
			try {
				if (global.__gbNameSetN === void) global.__gbNameSetN = 0;
				global.__gbNameSetN = global.__gbNameSetN + 1;
				if (global.__gbNameSetN <= 3) System.inform("gbname set " + global.__gbNameSetN);
			} catch (eY) { }
			_gbNames = v;
		}
	}

	function Layer(win, par)
	{
		window = win;
		parent = par;
		initFont();
		// M1：分配场景图 id 并登记父子关系。parent 通常是 Layer；但官方
		// `new Layer(win)`（父层是窗口）也合法，此时 par._gid 为 void ⇒ -1。
		// par 也可能是 null（官方脚本里 `new KAGLayer(null,null)` 这种
		// 无窗口实例是合法写法），所以必须排除 null 再取成员 —— 否则
		// `null._gid` 直接抛异常，M2f 的继承探针会整条挂掉。
		if (GalBoxVisual === void) return;
		_gid = GalBoxVisual.allocLayer();
		if (par !== void && par !== null && par._gid !== void) _parId = par._gid;
		_syncVisual();
	}

	function finalize()
	{
		// ⚠️ 析构**绝不能抛**。
		//
		// TJS2 的 GC 可以在任意一拍（包括别的标签执行到一半）回收一个已经
		// 没人引用的 Layer。这时 finalize() 里抛出的异常不会有人接，会被
		// **当前正在执行的那段脚本**捕获，于是错误挂在完全无关的标签上。
		//
		// 2026-12-08 REALTAP 实测就是这么炸的：first.ks 第 25 行的 [l] 报
		// 「system/LineBreak.asd 行 5 / Member "removeLayer" does not exist」——
		// 真因是 [l] 触发的折行测量里分配了临时层、GC 顺手回收旧层，而
		// 那一刻引擎正在拆（GalBoxVisual 已不可用）。
		//
		// 所以：① typeof 软探测（直接读未定义的名字本身就会抛）；
		//        ② 整段包 try —— 析构失败最多是宿主侧少删一条画层记录，
		//           不该连带把剧情链打断。
		try
		{
			if (typeof GalBoxVisual === "undefined") return;
			if (GalBoxVisual === void) return;
			if (_gid < 0) return;
			GalBoxVisual.removeLayer(_gid);
			_gid = -1;
		}
		catch(eFin) {}
	}

	function loadImages(storage, key)
	{
		// M2E51_BEGIN —— NOLVOID 负向对照按此标记整段删除
		// 官方契约（M2e-51 实测修正）：loadImages(storage, key) 无 taginfo
		// 时返回 **void** —— 官方 AnimationLayer.loadImages
		//（AnimationLayer.tjs:483-487）这样消费返回值：
		//     var taginfo = super.loadImages(elm.storage, elm.key);
		//     if(taginfo) { (Dictionary.assign incontextof taginfo)(elm, false); }
		// 骨架曾返回 -1（M2e-2 时代的「图像编号，-1 表示失败」是错误契约）
		// ⇒ -1 为真值 ⇒ 被当 taginfo 参与 incontextof 调用 ⇒ AsObject on
		// int 抛错 = M2e-49/50 的实测停点 `Cannot convert the variable type
		// ((int)-1 to Object)`。修复后语义：无 taginfo ⇒ void ⇒
		// if(taginfo) 走 false 分支。
		// （对照翻转法：NOLVOID 夹具 drop 本段后，函数体只剩下面的
		// return -1; 并被激活，精确复现同一实测停点。）
		// M3e：真解码。官方两种调用形态都要吃：
		//   Layer.loadImages(elm)                    ← GraphicLayer:365 `super.loadImages(elm)`
		//   AnimationLayer 里 super.loadImages(elm.storage, elm.key)
		// 所以第一个参数可能是字典（elm）也可能是字符串。
		var st = "";
		// M126 诊断：loadImages 到底被调到没有、被什么条件挡下。
		// 真包「有字没图」时，这三条计数能一眼分清是「没人调」还是
		// 「调了但 storage 空 / 图层没分配 gid」。
		try { kag.mainConductor.__liCalls++; } catch(eLC) {}
		if(typeof storage == "Object")
		{
			try { if(storage.storage !== void) st = "" + storage.storage; } catch(e) { st = ""; }
		}
		else if(typeof storage == "String") st = storage;
		if(st == "") { try { kag.mainConductor.__liSkipSt++; } catch(eLS) {} }
		if(_gid < 0) { try { kag.mainConductor.__liSkipGid++; } catch(eLG) {} }
		if(st != "" && GalBoxVisual !== void && _gid >= 0)
		{
			var okv = 0;
			try { okv = GalBoxVisual.decodeImage(_gid, st); }
			catch(e) { okv = 0; try { kag.mainConductor.__imgThrow = "" + e.message; } catch(eIT) {} }
			if(okv == 1)
			{
				__imageLoads++;
				__imageStorage = st;
				setImageSize(GalBoxVisual.imageWidth(_gid), GalBoxVisual.imageHeight(_gid));
				// M3g：图层框还没尺寸时按图幅撑开。官方 base 层在
				// MainWindow 启动时已被 setImageSize(scWidth,scHeight) 撑满，
				// 不会走到这里；只有 `image layer=...` 现建的层 width/height
				// 还是 0，不撑开就会在平台上被裁成 0×0（画了也看不见）。
				if(width <= 0 || height <= 0) setSizeToImageSize();
			}
			else
			{
				__imageFails++;
				__imageErr = st;
				try { kag.mainConductor.__imgFails++; kag.mainConductor.__imgErrTxt = st; } catch(eIF) {}
			}
		}
		try { if(__gbLiLog < 40) { __gbLiLog++; Debug.message("[li] st="+st+" w="+imageWidth+" h="+imageHeight+" f="+__imageFails+" gid="+_gid); } } catch(eLg) {}
		return;
		// M2E51_END
		return -1;
	}

	// M195：官方 Layer.assignImages(src) 把 src 的图像面赋给本层，并把
	// 本层的图像尺寸/层尺寸对齐到该图。骨架以前是空函数 ⇒ 触屏箭头、
	// 遮罩、点击光标这些「先 loadImages 再 assignImages 到别的层」的层
	// 永远 0×0，快照里 picturedInWindow 恒为 0，画面全黑。
	function assignImages(src)
	{
		if(src === void) return;
		var st = "";
		try { st = "" + src.__imageStorage; } catch(eAS) { st = ""; }
		if(st != "" && st != "undefined" && st != "void") { loadImages(st); return; }
		try
		{
			if(src.imageWidth > 0 && src.imageHeight > 0)
			{
				setImageSize(src.imageWidth, src.imageHeight);
				if(width <= 0 || height <= 0) setSizeToImageSize();
			}
		}
		catch(eAS2) {}
	}

	function setPos(l, t, w, h)
	{
		left = l;
		top = t;
		width = w;
		height = h;
		_syncVisual();
	}

	function setImagePos(x, y)
	{
		imageLeft = x;
		imageTop = y;
	}

	function setMode() {}
	function focus() {}
	function removeMode() {}

	// M2E48_BEGIN —— NODRAWTEXT 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的**文字绘制面**：drawText(x, y, text, color, opa,
	// type, shadowlevel, shadowcolor, shadowwidth, shadowofsx, shadowofsy)。
	// MessageLayer.processCh（MessageLayer.tjs:1287-1296）布局计算后调
	// lineLayer.drawText —— M2e-47 宿主空闲泵落地后 processCh 首次真执行，
	// run 44883997275 实测停点正是 `Member "drawText" does not exist`
	//（经 Conductor.tjs:189 重抛，タグ : ch 上下文）。
	//
	// 官方调用形态有两种：6 参（无阴影/无镶边）与 11 参（edge / shadow），
	// 第 7 参起给官方默认值即可同时覆盖两种形态。骨架不真画（无字形、
	// 无光栅化），只把参数收下来让布局脚本继续往前跑；返回值官方为
	// void，调用方不读。
	function drawText(x, y, text, color, opa, type,
		shadowlevel = 0, shadowcolor = 0, shadowwidth = 1,
		shadowofsx = 0, shadowofsy = 0)
	{
		if (GalBoxVisual === void) return;
		if (_gid < 0) return;
		// 只收 (x, y, 正文, 颜色)：阴影/镶边属于渲染细节，M1b 再补；
		// 平台侧此刻要的是「哪一层、在哪儿、画什么字」。
		// M4q：把字号一起交给平台。官方 MessageLayer 的每个 glyph 位置是用
		// font.height 算出来的；平台侧若自己猜字号，就会出现「位置是精确的、
		// 字是错的」——真实剧本 20+ 字一行时直接叠成一团。
		// 官方 MessageLayer.tjs:933 写的是 `lineLayer.font.height = - _fontSize;`
		// —— Kirikiri 的 Font.height **负数**表示「像素高」，正数表示点数/EM。
		// 取绝对值才是平台要用的字号；第一版没取绝对值，-24 被下面
		// 的兜底打成 16，真实游戏（字号 24~30）反而比骨架更糊。
		var fs = 0;
		try { if(font !== void && font.height !== void) fs = font.height; } catch(e) { fs = 0; }
		if(fs < 0) fs = -fs;
		// 26/24：官方 MessageLayer.tjs:263 `defaultFontSize = 24`。骨架这边
		// 原先兜底 16 是「猜」的，跟官方默认不一致 —— 真实剧本一行 20+ 字
		// 时，位置按 16 算、字按 16 画，看着小且挤。统一到官方默认值。
		if(fs < 1) fs = 24;   // 与 Font.getTextWidth 的兜底保持一致
		GalBoxVisual.drawText(_gid, x, y, text, color, fs);
	}
	// M2E48_END

	// M2E52_BEGIN —— NOHOLDALPHA 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的 holdAlpha 成员：「アルファ情報を保持」——
	// loadImage 系操作时是否保留 alpha 通道的开关。官方
	// AnimationLayer.loadImages（AnimationLayer.tjs:703，M2e-51 修复后
	// 泵驱动的 l 路径真执行到此处）写它：`holdAlpha = false;`（elm.mode
	// 分支）—— run 44899892227 的实测停点
	// `Member "holdAlpha" does not exist`。骨架不真画，只把布尔状态存住
	// 让官方脚本继续往前跑。KAGLayer.tjs:376-397 还会读/写它（fill/operate
	// 助手的前后保存），所以必须是可读写的实例成员。
	var holdAlpha = false;
	// M2E52_END

	// M2E53_BEGIN —— NOADJUSTGAMMA 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的 adjustGamma(rgamma, rfloor, rceil, ggamma,
	// gfloor, gceil, bgamma, bfloor, bceil)：伽马修正（9 参）。官方
	// AnimationLayer.applyColorCorrection（AnimationLayer.tjs:796，M2e-52
	// 修复后泵驱动的 l 路径真执行到此处）调用它 —— run 44899892227 的
	// 实测停点 `Member "adjustGamma" does not exist`（param.grayscale void
	// 跳过 doGrayScale 后第一个缺的就是它）。骨架不真画，收参不画；
	// 返回值官方为 void，调用方不读。
	function adjustGamma(rgamma, rfloor, rceil, ggamma, gfloor, gceil,
		bgamma, bfloor, bceil)
	{
	}
	// M2E53_END

	// M2E55_BEGIN —— NOBRINGTOFRONT 负向对照按此标记整段删除
	// 官方 LayerIntf.cpp 的 bringToFront()：把图层提到最前面（z 顺序）。
	// 官方 showBreakGlyph（MessageLayer.tjs:2519，M2e-54 修复后泵驱动的 l
	// 路径真执行到此处）调 `glyphobj.bringToFront();` —— run 44903161505
	// 的实测停点 `Member "bringToFront" does not exist`。全类链
	// （AnimationLayer/KAGLayer/GalBoxLayer）都无定义，归 Layer 本体。
	// 裸标识符无参方法调用 ⇒ 骨架方法，收参不画（无 z 顺序），返回 void
	// 调用方不读。
	function bringToFront()
	{
	}
	// M2E55_END

	// M2E56_BEGIN —— NOCLICKSKIP 负向对照按此标记整段删除
	// 官方 AnimationConductor.onTag（AnimationLayer.tjs:288）分发 tag 时做
	// `var func = owner[obj.tagname]`，owner 是 AnimationLayer 实例（extends
	// KAGLayer extends 本 Layer 骨架）。M2e-55 修复后 l 路径 showBreakGlyph
	// 走到 AnimationLayer.loadAnimInfo 尾部 `seg.startProcess(true)`
	// （AnimationLayer.tjs:435，同步执行），seg 是新建的 AnimationConductor，
	// 它继承 KAGParser 骨架的 getNextTag() ⇒ 拿到队列首发 clickskip tag ⇒
	// onTag 里 `owner["clickskip"]` 在全类链无定义 ⇒ run 44915072205 的
	// 实测停点 `Member "clickskip" does not exist`（fatal 里两重错误块：
	// 外层「タグ : l」内层「タグ : clickskip」，正是 seg 内嵌在 l handler 里
	// 同步跑出、再被外层 catch 重抛的形态）。
	//
	// 归属判定（按决策树）：这是 `owner[obj.tagname]` 动态成员访问后被
	// `return func(obj)` 当方法调用（AnimationLayer.tjs:295），owner 是
	// Layer 派生实例 ⇒ 归 Layer 骨架的方法。返回语义：官方 MainWindow 的
	// clickskip handler（MainWindow.tjs:5095-5100）返回 0（step==0 ⇒
	// timerCallback continue），故这里 return 0 而不是 void —— 返回 void 会
	// 触发 Conductor.tjs:105 的 `onTag が void を返しました` 新异常。
	function clickskip(elm) { return 0; }
	// M2E56_END

	// M66_BEGIN --- @trans 以前是空函数，可 KAG 那边已经把计数加上去了
	//
	// 调用链：MainWindow.tjs:5485 `getLayerPageFromElm(elm,false).beginTransition(elm)`
	//   -> GraphicLayer.tjs:120 `comp.stopTransition(); super.beginTransition(elm, comp)`
	//   -> KAGLayer.tjs:189 记 transExchange / time / withchildren，然后
	//      `inTransition = true; window.transCount++;` 再 super 下来
	//   -> 本文件，原来只有一个 `{}`。
	//
	// 于是每次 @trans 都把 transCount 加了 1 却永远回不去。`[wt]`
	//（MainWindow.tjs:3234 waitTransition）看到 transCount != 0 就挂起等
	// conductor 的 'trans' 事件，而那个事件只在 onTransitionCompleted 里发 ——
	// 永远不会来。真包的 `*title_reload` 正是
	// `[begintrans] -> [syspage uiload page=back] -> [endtrans]`
	//（endtrans 展开后带 [wt]），所以标题画面直接卡死。
	//
	// 我们是单页模型：没有真正的背面页可交换，也没有时间轴（M22 的约定是
	// 宿主只收过渡参数、不做动画）。那么过渡在这里就是「瞬时完成」——
	// 参数照样上报给平台，同时把 KAG 那边的计数补齐。
	//
	// 有意不调 onTransitionCompleted：那条路会进 GraphicLayer.atEndOfTransition，
	// 里面要 assign(src) / window.exchangeForeBack() / callExchangeInfo() 这些
	// 前后页专用方法。单页模型里它们没有意义，我们的 Window 骨架里也没有，
	// 抛出来只会把整条脚本打断。
	property comp
	{
		// 没有独立的背面页，指回自己：让 GraphicLayer.beginTransition 里那句
		// `comp.stopTransition()` 不抛，也不会真的换掉什么。
		getter { return this; }
	}

	function stopTransition() {}

	function beginTransition(method, withchildren, src, elm)
	{
		// M184 —— 两个真缺陷：调用形状 + 计数归零。
		//
		// ① 形状：GraphicLayer.tjs:120 只传两个参数 `(elm, comp)`，所以到这里
		//    method 收到的是 elm 字典，真名在 elm.method、时长在 elm.time；
		//    原来 `"" + method` 把字典 toString 当方法名、ms 恒 0 上报。
		//
		// ② 计数：KAGLayer 先 `window.transCount++` 再 super 下来，我们 -1 只
		//    抵得掉「成功走到这一行」的那一次。中间任一成员抛出，++ 就不还，
		//    transCount 卡 1，`[wt]` 的 waitTransition 见 !=0 便 wait('trans')，
		//    而单页模型永不发该事件。官方 KAG3 demo first.ks:103-107
		//    `[backlay][layopt page=back][trans][wt]` 30 句后停死即此。
		//    瞬时完成语义下计数本就该是 0，直接归零（多图层并发同样成立）。
		try
		{
			var ms = 0, m = "";
			if(method !== void && typeof method == "object")
			{
				if(method.time !== void) ms = +method.time;
				if(method.method !== void) m = "" + method.method;
			}
			else
			{
				if(method !== void) m = "" + method;
				if(elm !== void && elm.time !== void) ms = +elm.time;
			}
			GalBoxVisual.setLayerTransition(_gid, ms, m);
		}
		catch(eT1) {}
		try
		{
			this.inTransition = false;
			if(window !== void) window.transCount = 0;
			// M184b：`transCount` 真正的宿主是 MainWindow（`var transCount`），
			// waitTransition 读的是 `kag.transCount`（`this` 就是 kag）。
			// 层上的 `window` 未必指向同一个对象，所以这里必须再按 kag 复位一次，
			// 否则 `[wt]` 依旧看到非零、依旧 wait('trans') —— 探针实测 lt=wt 停死。
			if(typeof kag != "undefined" && kag.transCount > 0) kag.transCount = 0;
		}
		catch(eT2) {}
	}
	// M66_END

	function onTransitionCompleted(dest, src) {}
}
)GALBOXSHIM";

static const char kShimSrc3[] = R"GALBOXSHIM(// GalBoxWindow.tjs — GalBox 自写的 `Window` 骨架（**非官方**，Milestone 2e-3）
//
// 官方 `Window` 是 kirikiri2/src/core/visual/WindowIntf.cpp 里的**原生类**
// （同样绑死 Windows tp_stub）。KAG 的主窗口脚本 `MainWindow.tjs`（150 KB，
// 5893 行）第 7 行就是 `class KAGWindow extends Window`，所以没有 Window，
// 官方启动链就停在 MainWindow.tjs —— run #36 实测的阻塞点正是
// `Member "Window" does not exist` @ MainWindow.tjs:7。
//
// 与 GalBoxLayer.tjs 同理：这是**过渡骨架**，只提供成员占位，让继承成立，
// 从而把下一批缺口逼出来。它**不创建窗口、不处理输入、不绘制**。
//
// 成员清单来自对 MainWindow.tjs 的实际统计（`super.*` 调用 + 未在
// KAGWindow 内用 var 声明过的窗口相关标识符）：
//   super.Window() / finalize(...) / onCloseQuery(...) / close(...)
//   super.onMouseDown(...) / onKeyDown(...) / super.onMouseWheel(...)
//   以及 caption / visible / width / height / layer / primaryLayer /
//   children / parent / menu / fullScreen / cursor 等窗口属性。
//
// 说明：TJS2 里子类的同名成员优先于父类，所以这里多给几个成员不会覆盖
// KAGWindow 自己的定义（例如它自定义的 restore 是「栞的恢复」，与窗口的
// restore 不是一回事）。

// 光标形状常量(cr*)同样**不再自造** —— 官方常量表 GalBoxConsts.tjs 逐字提供
// （M2e-3 时这里自造过 crArrow=0，官方其实是 -2）。

class Window
{
	// ---- 窗口属性（占位） ----
	var caption = "";
	var captionLayer;
	var visible = true;
	var width = 640;
	var height = 480;
	var layer;
	// M195：真包 MainWindow.tjs 的 primaryLayer getter 字节码是
	//   global -> gpd "Window" -> gpds "primaryLayer" -> chgthis this -> getp
	// 也就是「在**类对象**上按 IGNOREPROP 取成员，再换 objthis 解引用」。
	// 只有把 primaryLayer 声明成 property（有 getter/setter 的属性上下文），
	// 类对象上才有可被 `*` 执行的属性体；写成 `var` 时取到的是普通值，
	// `*` 直接 TJS_E_INVALIDTYPE，整条 react/AfterInit 链就断在这里。
	var _primaryLayer;
	property primaryLayer
	{
		getter() { return _primaryLayer; }
		setter(v) { _primaryLayer = v; }
	}
	var children = [];
	var parent;
	var menu;
	var fullScreen = false;
	var focused = false;
	var cursor = 0;
	// M93: 真包 MainWindow.tjs 读 this.drawDevice / drawDeviceScreen
	var drawDevice = 0;   // void 不会建成成员，用 0
	var drawDeviceScreen = 0;
	var hintText = "";
	// M103：原生 Window 的客户区尺寸（去掉边框后的内宽高），真包 MainWindow 直接读。
	var innerWidth = 640;
	var innerHeight = 480;
	var innerLeft = 0;
	var innerTop = 0;
	var isValidFlag = true;
	// M122：具名图层注册表（见构造函数里的说明）
	var names;
	// M128：KAGEX 的 UI 归档对象（UILoader 产出）。quickmenu 的第一句就是
	// `new DialogLayer(this, uibase, "QuickMenu")`，而 uibase 来自
	// `window.uibase` —— 少这个成员，退出码看似一样，但 UI 链永远建不起来。
	var uibase;

	// M2E8_STYLE_BEGIN —— M2e-8 负向对照夹具按这对标记整段删掉，用来证明
	// 这三个成员确实是官方 MainWindow.tjs:313-320 所必需，不是摆设。
	// 常量 bsSingle / bsDialog 已在官方常量表 GalBoxConsts.tjs 里（M2e-4 逐字抄），
	// 这里缺的只是 Window 原生对象上的可写属性。
	var borderStyle = 1;   // bsSingle
	var innerSunken = false;
	var showScrollBars = false;
	// M2E8_STYLE_END

	// M2E28_BEGIN —— NOWINLEFT 负向对照按此标记整段删除
	// 官方 WindowIntf 的**窗口左上角坐标** left / top（屏幕坐标）。
	// M2e-27 补上 VideoOverlay 后启动链停在 MainWindow.tjs:438：
	//   `if(this.width + this.left > System.desktopLeft + System.desktopWidth)`
	//   `left = ((System.desktopWidth - this.width) >> 1) + System.desktopLeft;`
	//   （439/441 两行还会回写 left/top 做居中修正）
	//
	// 注意归属：这是 **Window** 的成员，不是 Layer 的 —— Layer 骨架
	// 早在 M2e-2 就有 var left/top（GalBoxLayer.tjs:34-35），别被同名骗了。
	// 全库读点都在 KAGWindow / MainWindow 里（this.left、left = …），
	// 初值 0 = 原生默认（窗口初始位置）。
	var left = 0;
	var top = 0;
	// M2E28_END

	function Window()
	{
		// M122：真包 KAG 用 `window.names[name]` 索引具名图层
		//（main/custom.tjs 的 createLayer、sysscn/quickmenu.tjs 的
		//  EventProxyLayer 都读它；main/yuzu_*.tjs 里 `kag.current.names.xxx`
		//  满屏都是）。上层没这个字典 ⇒ EventProxyLayer 抛
		//  「レイヤ customがありません」⇒ AfterInit/Initialize 全挂。
		// M128：这里必须给**容错**的 names，不能是空 `%[]`。
		// KAGEX 的 EventProxyLayer 读 `window.names[tag]`，tag 是 uipsd 里
		// 切出来的层名（custom / save / load / …）。我们没有 PSD 解析，
		// 空字典 ⇒ 立刻 "レイヤ customがありません" ⇒ quickmenu 建不出来，
		// 整条启动链在剧本之前就死。
		// 兜底层由文件末尾的 __gbMakeUiBase 提供（不可见、0×0，只保证
		// 「这个名字存在」）；真 UI 要等 PSD 层实现。
		// KAGEX 的 UI 归档：`uibase.names[tag]` 才是快捷菜单找的东西。
		// 我们没有 uipsd/*.pimg 的解析器，于是给一组「存在但不可见」的层，
		// 让 quickmenu / saveload / backlog 这些组件能建起来。
		var gbUiStubOn = 1;
		try { gbUiStubOn = global.__gbUiStubOn; } catch (e) { gbUiStubOn = 1; }
		names = %[];
		if (gbUiStubOn) {
			try {
				uibase = global.__gbMakeUiBase(this);
				names = uibase.names;
			} catch (e) {
				names = %[];
			}
		}

		// M2e-7：官方 Window 构造时会带出一个 Menu 对象；KAGWindow 的
		// KAGWindow_createMenus() 直接写 `menu.add(...)`，不会自己 new Menu。
		// 骨架里补上这一句，才能让菜单脚本继续往下走。
		menu = new Menu(this);
		// M1：把窗口根登记进场景图。这里宽高传 0 ⇒ 宿主用自己的屏幕尺寸
		// （骨架的 width/height 是 640x480 占位值，KAGWindow 之后才覆盖成
		// scWidth/scHeight，构造那一刻还没有真值）。
		if (GalBoxVisual !== void) GalBoxVisual.setWindow(0, 0, 1);
	}

	function finalize() {}

	// ---- 生命周期 ----
	function close() {}
	function onCloseQuery(q) {}
	function onResize(width, height) {}
	function onTimer(tick) {}
	function onDraw() {}
	function onActivate(activate) {}
	function onDeactivate() {}

	// ---- 输入 ----
	function onMouseDown(x, y, button, shift) {}
	function onMouseUp(x, y, button, shift) {}
	function onMouseMove(x, y, shift) {}
	function onMouseWheel(shift, x, y) {}
	function onKeyDown(keycode, shift) {}
	function onKeyUp(keycode, shift) {}
	function onKeyPress(keycode) {}

	// ---- 属性设置（占位） ----
	function setCaption(cap) { caption = cap; }
	function setMenu(m) { menu = m; }
	function setSize(w, h) { width = w; height = h; }
	function setCursor(c) { cursor = c; }
	function setFullScreen(flag) { fullScreen = flag; }
	function setFocused(flag) { focused = flag; }
	function setHint(t) { hintText = t; }
	function getWidth() { return width; }
	function getHeight() { return height; }

	// M101：真包 MainWindow.tjs 在 clearMotionD3DAdaptor / ActionWindow /
	// PoolWindow 等处统调 `setZoom(numer, denom)`（Kirikiri 原生 Window 的
	// 缩放接口，配合只读属性 zoomNumer / zoomDenom）。iOS 侧我们不缩放窗口，
	// 记下数值即可，否则继承链上找不到方法，整段 Initialize 断掉。
	var zoomNumer = 1;
	var zoomDenom = 1;
	function setZoom(numer, denom)
	{
		if (typeof numer != "undefined") zoomNumer = numer;
		if (typeof denom != "undefined") zoomDenom = denom;
		return 0;
	}
	function getZoom() { return %[ "numer" => zoomNumer, "denom" => zoomDenom ]; }

	// 官方 KAGWindow 构造里紧接着会调 setInnerSize(scWidth, scHeight)，
	// 并用 add(child) 把 Timer / Layer / Conductor 等子对象登记到窗口。
	// 骨架只做占位：尺寸记在 width/height，子对象记在 children。
	//
	// 官方 KAGWindow 构造里紧接着会调 setInnerSize(scWidth, scHeight)，
	// 并用 add(child) 把 Timer / Layer / Conductor 等子对象登记到窗口。
	// 骨架只做占位：尺寸记在 width/height，子对象记在 children。
	function setInnerSize(w, h) { width = w; height = h; innerWidth = w; innerHeight = h; }
	function add(child) { children.add(child); return child; }

	// ---- 绘制 / 重绘（占位，不做任何事） ----
	function redraw() {}
	function restore() {}
	function minimize() {}
	function maximize() {}
	function clear() {}

	// ---- 图层（占位） ----
	function createLayer(w, h, type) {}
}

// ---- [GalBox M34] 用官方 override 扩展点还原「原版画面尺寸」 ----
// 官方 KAG3 的 Config.~new 是给 640x480 的模板（;mw = 640-32 /
// ;mh = 480-32），而本作真机是 1280x720。游戏自己的 main/Config.tjs 里
// 写得很清楚：
//     ;scWidth = 1280;   ;scHeight = 720;
//     ;mw = 800-32;      ;mh = 200-32;
//     ;ml = (window.scWidth - mw) \2;
//     ;mt = window.scHeight - mh - 16;
// 但那份 Config 是 KAGEX 语法（满篇 `@set (...)` 指令），官方 KAG3 的
// Initialize 解析不了，直接塞进去会在 `@set` 那行编译失败。
//
// 官方在 MainWindow.tjs:274 和 MessageLayer.tjs:499 都留了
// `*_config_override` 扩展点（`incontextof this`，在 _config 之后调用），
// 这里就用它把上面三组数值原样落进去 —— original/ 里一行官方脚本不改，
// 排版却和原版一致：文字在 768 宽里折行（不是 608），消息框居中贴底
// （left=256, top=536），而不是贴在左上角。
global.KAGWindow_config_override = function () {
	try {
		scWidth = System.screenWidth;
		scHeight = System.screenHeight;
	} catch (e) {
	}
};

global.MessageLayer_config_override = function () {
	try {
		mw = 800 - 32;   // 768
		mh = 200 - 32;   // 168
		ml = (window.scWidth - mw) \ 2;
		mt = window.scHeight - mh - 16;
	} catch (e) {
		mw = 800 - 32;
		mh = 200 - 32;
		ml = 16;
		mt = 16;
	}
};

// ---- [GalBox M128] KAGEX 的 UI 栈替身（uibase） ----
//
// KAGEX（新版 KAG）的界面不是脚本里画出来的，而是 UILoader 从 `uipsd/*.psd`
// 里按标签切层、再由 `uibase.names[tag]` 交给各个 UI 类用。我们还没有 PSD
// 解析，于是 `sysscn/quickmenu.tjs` 的 EventProxyLayer 构造时
// `owner.names["custom"]` 拿到 void，直接
//
//     EventProxyLayer: レイヤ customがありません
//
// 抛出，把 custom.tjs → quickmenu.tjs 这条加载链整个打死 —— 连剧本都还没开始。
//
// 这里给一个「任何 tag 都给一个不可见空层」的 names 表：快捷菜单的按钮照样
// 会被建出来（看不见、点不到），但启动链能继续往前走，剧本与画面不受影响。
// 真要能看见这些按钮，得等 PSD 层实现（uibase/UILoader），届时这个替身
// 会被真 UI 覆盖 —— 游戏自己的 UILoader 在 uipsd 解析成功时会自己建 uibase。
// 装 UI 替身用的最小对象。**不能用 `new Object()`**：我们的引擎没注册全局
// `Object` 类，一调就是 Member "Object" does not exist；也不能用 `%[]` 字典
// （字典没有 setCallMissing）。脚本类实例才是 tTJSCustomObject，两条都成立。
// 装 KAGEX UI 的最小对象。**必须是真 Layer**：早先用「脚本类实例 + missing()」
// 的做法在真包里直接撞 Invalid object context（KAGEX 会把它当真正的层用，
// 读 window/parent/hitType，还会塞进场景图），反而比没有死得更早。
// 这里每个 tag 都造成一个真 Layer（0×0、不可见），有名字、有 window、能进场景图，
// 只是没有像素 —— 快捷菜单能建出来、点不到，但启动链能继续走到剧本。
// 替身层的类：真 Layer（进场景图、有 window/parent/几何）+ KAGEX 按钮常用的
// 那几个成员。直接 `new Layer()` 不够 —— 真包只走一步就读 `enabled`
// （quickmenu.tjs:1 `Member "enabled" does not exist`）。
class __GbUiLayer extends Layer
{
	var isUiStub = 1;
	var enabled = 0;
	var focusable = 0;
	var canFocus = 0;
	var hitType = 0;
	var hitThreshold = 0;
	var isClickable = 0;
	var buttonType = 0;
	var checked = 0;
	var group = 0;

	function __GbUiLayer(win, par)
	{
		super.Layer(win, par);
		// 引擎里 missing() 只有在「missing 旗标」打开后才会被查（setCallMissing
		// 就是开旗标），否则直接抛 Member "x" does not exist。
		try { setCallMissing(1); } catch (e) { }
	}

	// 缺成员分两类：
	//  · 方法（toggle/show/hide/...）→ 回一个空的 TJS 函数，调用不炸；
	//  · 数据成员 → 回 void，让 `if(x.foo)` 保持假。
	// 名字表直接照抄 quickmenu 的字符串表（GALBOX_DUMP_CTX 反汇编里能读到），
	// 猜太多会污染 `if` 判断，所以只收确实被调用的动词。
	function missing(nm)
	{
		if (nm === void || nm === null) return void;
		var key = "" + nm;
		if (global.__gbUiNoopMethod(key) == 1) return global.__gbNoop;
		// 其余一律再给一个替身层：KAGEX 拿 `names.tag` 之后常常接着取它的
		// 成员（`names.tag.x`），回 void 会变成「(void) to Object」直接中断
		// （M129 实测 react.tjs）。黑名单里的字典成员仍然回 void。
		if (key == "count" || key == "length" || key == "isUiStub" || key == "isUiNames")
			return void;
		var l = void;
		try { l = global.__gbMakeUiLayer(key, window); } catch (e2) { l = void; }
		return l;
	}
}

global.__gbNoop = function () { return void; };

global.__gbUiMethodNames = [
	"toggle", "show", "hide", "open", "close", "pop", "imm", "wait", "move",
	"notify", "start", "stop", "update", "setVisible", "setOption", "setPos",
	"setSize", "setPosition", "setOpacity", "setImageSize", "setImagePos",
	"fadein", "fadeout", "fade", "resetPosition", "resetMouseCursor",
	"getMouseCursor", "getPosition", "getOpacity", "coverParent",
	"addPlugin", "addHook", "addSystemHook", "addAfterInitCallback",
	"setDelayedTrigger", "callHook", "callDefaultModeChangeProc",
	"onMouseDown", "onMouseUp", "onMouseMove", "onMouseEnter", "onMouseLeave",
	"onButtonEnabled", "onButtonEnter", "onButtonLeave", "onButtonRightClick",
	"onPrimaryRightClick", "onScreenMouseMove", "onScreenMouseLeave",
	"onVisibleChanged", "beginAction", "execute", "clear", "load", "save",
	"invalidate", "invalidateLinkObjects", "activate", "deactivate"
];

global.__gbUiNoopMethod = function (key) {
	var i;
	for (i = 0; i < global.__gbUiMethodNames.count; ++i) {
		if (global.__gbUiMethodNames[i] == key) return 1;
	}
	return 0;
};

global.__gbMakeUiLayer = function (name, win) {
	var l;
	// 造替身层时把「给 Layer 配 names」关掉，否则 Layer 构造里又会去配 names，
	// 递归下去是指数级（见 __gbMakeUiNames 的注释）。
	var prev = 0;
	try { prev = global.__gbUiMaking; } catch (e) { prev = 0; }
	global.__gbUiMaking = 1;
	try {
		l = new __GbUiLayer(win, null);
	} catch (e) {
		// 连 Layer 都造不出来的极端情况（比如骨架被裁），退回最简字典。
		l = %[ "name" => "" + name, "visible" => false,
		       "left" => 0, "top" => 0, "width" => 0, "height" => 0,
		       "opacity" => 0, "window" => win, "parent" => null ];
		return l;
	}
	global.__gbUiMaking = prev;
	try { l.name = "" + name; } catch (e) { }
	try { l.visible = false; } catch (e) { }
	try { l.left = 0; l.top = 0; l.width = 0; l.height = 0; } catch (e) { }
	try { l.opacity = 0; } catch (e) { }
	return l;
};

// KAGEX 的标准 UI 标签（quickmenu 的 QuickMenuButtonList 默认值）。
global.__gbUiTagTable = [
	"10s", "169", "20s", "43", "5s", "Progresicon", "Progresmeter", "_dw1",
	"_dw10", "_key1", "_key2", "_next_more", "_num", "_off", "_on", "_slider",
	"_textedit", "_up1", "_up10", "_val", "about", "addlist", "after", "all",
	"allkeys", "auto", "automode_n", "automode_s", "automode_v", "back", "backlog", "backone",
	"backskip", "base", "bgload", "bgv2disable", "block", "boss_img1", "boss_img2", "boss_min",
	"boss_user", "bt01", "bt02", "bt03", "bt04", "bt05", "bt06", "bt07",
	"bt08", "bt09", "bt10", "bt_dif_next", "bt_dif_prev", "bt_koh", "bt_mak", "bt_morenext",
	"bt_moreprev", "bt_mur", "bt_next", "bt_prev", "bt_ren", "bt_rok", "bt_yos", "btdell",
	"btkyo", "btmak", "btmur", "btn1", "btn2", "btn3", "btn4", "btn5",
	"btn6", "btovr", "btren", "btsub", "btyos", "c_mini", "c_select", "c_special",
	"cancel", "caption2_lay", "caption_lay", "cgmode", "ch0", "ch1", "ch10", "ch11",
	"ch2", "ch3", "ch4", "ch5", "ch6", "ch7", "ch8", "ch9",
	"chapter_bg", "char1", "char10", "char11", "char12", "char2", "char3", "char4",
	"char5", "char6", "char7", "char8", "char9", "chco_off", "chco_on", "chk",
	"chload", "chmove", "chname", "chsave", "chselect_gen", "chselect_hin", "chselect_koh", "chselect_kok",
	"chselect_mak", "chselect_mid", "chselect_mur", "chselect_ren", "chselect_rok", "chselect_rtr", "chselect_yas", "chselect_yos",
	"chv_off", "chv_on", "chv_test", "chv_view", "chvolume", "chvolume_val", "clearlist", "close",
	"cnt", "cnt_next", "cnt_pause", "cnt_play", "cnt_prev", "cnt_slider", "cnt_stop", "colorreset",
	"confirm_off", "confirm_on", "continue", "cp_auto", "cp_backone", "cp_backskip", "cp_full", "cp_load",
	"cp_log", "cp_min", "cp_next", "cp_nextscn", "cp_none", "cp_option", "cp_prev", "cp_prevscn",
	"cp_qload", "cp_qsave", "cp_save", "cp_scnchart", "cp_skip", "cp_title", "cp_vsave", "csel_owin",
	"csel_read", "csel_unr", "csel_win", "ctrl_capt", "ctrl_force", "ctrl_hide", "ctrl_init", "ctrl_load",
	"ctrl_move", "ctrl_mybg", "ctrl_read", "ctrl_save", "custom", "cv", "data", "data_noth",
	"datach", "datacopy", "dataload", "delete", "dellist", "detail", "disabling_off", "disabling_on",
	"doubleclick", "down", "down_off", "down_on", "downdisable", "dsgesture", "edit_name", "edit_text",
	"edithold", "edithold_off", "edithold_on", "end", "endreplay", "entouch", "esc_boss", "esc_cancel",
	"exchview", "exit", "extra", "fav", "favvoice", "first", "flowchart", "fontselect",
	"fopt_h", "fullscreen", "game", "gen_off", "gen_on", "graphic01", "graphic02", "help_backspace",
	"help_ctrl1", "help_ctrl2", "help_enter", "help_pagedown", "help_pageup", "helptext", "helptext_lay", "hide",
	"hoho_off", "hoho_on", "hold", "home", "hsel_f", "hsel_in", "hsel_m", "hsel_out",
	"icon_auto", "icon_backlog", "icon_backskip", "icon_fav", "icon_flowchart", "icon_fnoff", "icon_full", "icon_load",
	"icon_min", "icon_nextscene", "icon_nextselect", "icon_prevscene", "icon_prevselect", "icon_prevtxt", "icon_qload", "icon_qsave",
	"icon_save", "icon_skip", "icon_system", "icon_title", "imgsave", "index", "init", "item",
	"item0_cp", "item1_cp", "item2_cp", "item3_cp", "item_icon", "item_menu", "item_meter", "item_touchui",
	"jump", "jumpmode", "kao", "key_0", "key_1", "key_2", "key_3", "key_4",
	"key_5", "key_6", "key_7", "key_8", "key_9", "key_a", "key_b", "key_c",
	"key_d", "key_delete", "key_e", "key_end", "key_f", "key_f1", "key_f10", "key_f11",
	"key_f12", "key_f2", "key_f3", "key_f4", "key_f5", "key_f6", "key_f7", "key_f8",
	"key_f9", "key_g", "key_h", "key_home", "key_i", "key_insert", "key_j", "key_k",
	"key_keyboard", "key_l", "key_m", "key_n", "key_numpad0", "key_numpad1", "key_numpad2", "key_numpad3",
	"key_numpad4", "key_numpad5", "key_numpad6", "key_numpad7", "key_numpad8", "key_numpad9", "key_o", "key_p",
	"key_q", "key_r", "key_s", "key_space", "key_t", "key_u", "key_v", "key_w",
	"key_x", "key_y", "key_z", "koh_off", "koh_on", "kuchi", "link_off", "link_on",
	"listmode", "load", "loadlist", "lock1", "lock10", "lock11", "lock12", "lock2",
	"lock3", "lock4", "lock5", "lock6", "lock7", "lock8", "lock9", "lockmark",
	"log", "mainus", "mat_off", "mat_on", "menulink", "meswin", "mid_off", "mid_on",
	"min", "minimap", "minsection", "mitem", "mitem2", "msah_10", "msah_20", "msah_5",
	"msah_none", "msmv_no", "msmv_yes", "mur_off", "mur_on", "naka", "nest", "newgame",
	"next", "nextscene", "nextscn", "nextselect", "no", "none", "normal", "normalwindow",
	"off", "off_off", "off_on", "ok", "on", "option", "otf_off", "otf_on",
	"pad0", "page0", "page1", "page2", "page3", "page4", "page5", "page6",
	"page7", "page_add", "page_del", "page_dw1", "page_dw10", "page_end", "page_text", "page_top",
	"page_up1", "page_up10", "pagedown", "pageup", "pitem", "playback", "playlistinfo", "playpause",
	"plist_all", "plist_end", "plist_loop", "plist_next", "plist_pagedown", "plist_pageup", "plist_play", "plist_prev",
	"plist_stop", "plist_top", "plus", "pnext", "pprev", "prev", "prev_more", "preview_off",
	"preview_on", "prevscene", "prevscn", "prevselect", "prevtxt", "pslider", "pstop", "qload",
	"qmlock", "qsave", "random", "rclick", "read", "redtext", "release", "ren_off",
	"ren_on", "repeat_a", "repeat_s", "reset", "revert", "rock", "rok_off", "rok_on",
	"rtr_off", "rtr_on", "save", "savelist", "scenejump", "scenemode", "scnchart", "scramble",
	"scroll", "scroll_lay", "se", "search", "section", "select", "select_gen", "select_koh",
	"select_mak", "select_miz", "select_mur", "select_ran", "select_ren", "select_rok", "select_rtr", "select_yos",
	"separator", "singleclick", "skip", "skipall", "skipread", "skipst_f", "skipst_n", "skipst_t",
	"sl_btm", "sl_dw", "sl_top", "sl_up", "slider", "slider2", "soto", "speed",
	"sqr_off", "sqr_on", "start", "stop", "stopdeact_off", "stopdeact_on", "subsection", "sysse_se",
	"sysse_voice", "system", "tab_cg", "tab_character", "tab_dialog", "tab_game1", "tab_image", "tab_keyboard",
	"tab_mouse", "tab_scean", "tab_sound", "tab_touch", "tab_txt", "tab_window", "test", "text",
	"textedit", "thumbview", "title", "to_load", "to_qload", "to_save", "tool_off", "tool_on",
	"top", "touchui", "unreadtext", "up", "update", "use_speech", "userselect", "value",
	"vcwindow", "voice", "volchg", "volslider", "volume", "vreplay", "vsave", "vssync",
	"wavevolume", "wavevolume_val", "window", "windowmenu", "yas_off", "yas_on", "yes", "yos_off",
	"yos_on"
];


// names 是个「取不到就现造一个空层」的字典。TJS2 里没有给字典挂回调的办法
//（setCallMissing 只对自定义对象有效），但 `%[]` 的缺成员本来就是返回 void，
// 而 KAGEX 的 EventProxyLayer 拿到 void 才抛异常 —— 所以这里用脚本对象
// 包一层 missing()，把 22 个常用 tag 之外的访问也兜住。
class __GbUiNames
{
	var win = null;
	var isUiNames = 1;
	function missing(nm)
	{
		var key = "" + nm;
		// 字典自身的成员**必须**照旧返回 void：真包 MessageLayer 会读
		// names.count / names.setCallMissing 这类成员，如果这里给它们造一个
		// Layer 出来，算术/循环会拿对象当数字用，最后爆成
		// 「Invalid object context」（M129 实测）。
		if (key == "count" || key == "length" || key == "setCallMissing" ||
		    key == "clear" || key == "add" || key == "remove" || key == "exists" ||
		    key == "assign" || key == "clone" || key == "isValid" ||
		    key == "keys" || key == "values" || key == "saveStruct" ||
		    key == "loadStruct" || key == "hasMember" || key == "propertyKeys" ||
		    key == "setMissing" || key == "setObject" || key == "getObject")
			return void;
		var l = global.__gbMakeUiLayer(key, win);
		this[key] = l;
		return l;
	}
}

// 给任意对象配一份「取不到就现造」的 names。EventProxyLayer 的字节码是
//   this.target = owner.names[name]; if (this.target === void) throw ...
//（见 GALBOX_DUMP_CTX=EventProxyLayer 的反汇编），owner 是构造它的那个图层，
// 所以**每个图层**都得有一份能兜住的 names，光有 global.uibase 没用。
// 注意：**不做预填**。预填 22 个 tag 意味着每造一个 Layer 就要再造成 22 个
// Layer，而那些 Layer 又各要 22 个 —— 指数爆炸，真包直接死在 system.tjs 的
// 「Cannot convert the variable type (object) to int」（M129 实测）。
// 空缺由 missing() 按需现造，一次只造一个。
global.__gbMakeUiNames = function (win) {
	var names = new __GbUiNames();
	names.win = win;
	try { names.setCallMissing(1); } catch (e) { }
	return names;
};

// 把 `owner.names` 换成「取不到就现造」的版本。
//
// 这是 M129 的关键一步：KAGEX 图层的 `names` 是类里 `new Dictionary()` 出来的
// **原生字典**（反汇编 MessageLayer 构造 0x254 就是 `new Dictionary()`），
// 原生字典对未知键只回 void，EventProxyLayer 就抛「レイヤ xxxがありません」。
// 我们拿到 EventProxyLayer 读 names 的那一刻（C++ 侧的窄命中点），直接把
// owner 的 names 换成脚本对象，之后**任何** tag 都能按需现造 —— 不必猜
// 那张 561 个 tag 的清单。
global.__gbUiAdoptNames = function (owner) {
	if (owner === void || owner === null) return 0;
	var cur = void;
	try { cur = owner.names; } catch (e) { return 0; }
	var already = 0;
	try { already = (cur.isUiNames == 1) ? 1 : 0; } catch (e1) { already = 0; }
	if (already == 1) return 1;
	var win = void;
	try { win = owner.window; } catch (e2) { win = void; }
	// 往**原生字典**里补替身层，不换字典本身：游戏会用
	// `for(k in names)` / `names.count` 这类字典语义遍历它，换成脚本对象
	// 会丢语义（M129 实测：换完立刻出现「(void) to Object」）。
	var i;
	for (i = 0; i < global.__gbUiTagTable.count; ++i) {
		var t = global.__gbUiTagTable[i];
		var has = 0;
		try { has = (cur[t] === void) ? 0 : 1; } catch (e6) { has = 0; }
		if (has == 0) {
			try { cur[t] = global.__gbMakeUiLayer(t, win); } catch (e7) { }
		}
	}
	return 1;
};

// 往一个 names 字典里补替身层（图层属性 getter 里调用）。
global.__gbFillNames = function (dic, win) {
	var i;
	for (i = 0; i < global.__gbUiKnownTags.count; ++i) {
		var t = global.__gbUiKnownTags[i];
		var has = 0;
		try { has = (dic[t] === void) ? 0 : 1; } catch (e) { has = 0; }
		if (has == 0) {
			try { dic[t] = global.__gbMakeUiLayer(t, win); } catch (e2) { }
		}
	}
};

global.__gbMakeUiBase = function (win) {
	var cached = void;
	try { cached = global.__gbUiShared; } catch (e) { cached = void; }
	if (cached !== void) return cached;

	var names = global.__gbMakeUiNames(win);

	var ui = %[];
	ui.names = names;
	global.__gbUiShared = ui;
	return ui;
};

// 这套替身默认**开**（GALBOX_UI_STUB=0 可关）。它的目标是「UI 缺件不挡启动链」，
// 不是「UI 能用」；真 UI 仍要等 uipsd/*.pimg 的解析落地。
global.__gbUiStubOn = 1;
global.__gbUiErr = "";
try {
	global.uibase = global.__gbMakeUiBase();
} catch (e) {
	global.__gbUiErr = "" + e.message;
	try { Debug.message("uibase 构建失败: " + global.__gbUiErr); } catch (e2) { }
}
)GALBOXSHIM";

static const char kShimSrc4[] = R"GALBOXSHIM(// GalBoxPad.tjs — GalBox 自写的 `Pad` 骨架（**非官方**，Milestone 2e-6）
//
// 官方 `Pad` 是 kirikiri2 核心里的原生「文本垫窗口」类（PadIntf.cpp，
// 绑 Windows tp_stub）。KAG 的 UpdateConfig.tjs 在版本升级路径上用它显示
// 「从旧 Config.tjs 继承后的设置文本」，run #56 把根因钉死在：
//     UpdateConfig.tjs:79   global.configPad = new Pad();
//     fatal: Member "Pad" does not exist
//
// 官方对该实例的**全部用法**（UpdateConfig.tjs:79-84）只有 5 个可写属性，
// 没有方法调用、没有继承：
//     new Pad(); .text / .color / .title / .fileName / .visible
// ⇒ 一份纯 TJS2 骨架即可让这段配置升级逻辑走通，和 Layer/Window 骨架同理：
// 它**不创建窗口、不显示文本、不接受鼠标右键「保存」**，只为把下一批缺口逼出来。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：不要用 `...` 变参定义，也不要把 `invalidate`
// 之类对象关键字当函数名 —— 任何一个都会让整个 shim 语法错误、连带 Pad 装不上。

class Pad
{
	// UpdateConfig.tjs 实际写入的 5 个成员（全部可写，纯占位）
	var text = "";
	var color = 0;
	var title = "";
	var fileName = "";
	var visible = false;

	// M107：真包 LogWindow.tjs 用 `super.Pad(...)` 调基类构造，
	// 没有同名构造函数时 TJS2 找不到成员，整段 Initialize 断掉。
	function Pad(o = void) {}
}
)GALBOXSHIM";

static const char kShimSrc5[] = R"GALBOXSHIM(// GalBoxMenu.tjs — GalBox 自写的 `MenuItem` / `Menu` 骨架（**非官方**，Milestone 2e-7）
//
// 官方这两个类是 kirikiri2 核心里的原生类（MenuIntf.cpp，绑 Windows tp_stub）。
// KAG 的官方 `Menus.tjs` 第 149 行写着：
//     class KAGMenuItem extends MenuItem
// run #57（M2e-6 完成后）实测的下一缺口正是：
//     Member "MenuItem" does not exist @ Menus.tjs:149
//
// 官方脚本对这些对象的用法只有下面几类（逐条统计过 Menus.tjs / MainWindow.tjs）：
//   new MenuItem(owner, caption) / new MenuItem(owner, "-")
//   KAGMenuItem extends MenuItem，构造里调 super.MenuItem(window, caption)
//   MenuItem.add(item) / Menu.add(item)、children / caption / enabled / visible /
//   checked / radio / group / click / onClick / finalize
//   menu.accessible / menu.autoEnable / menu.stopRecur / menu.visible
//
// 与 Layer / Window / Pad 同理：这是**过渡骨架**，纯 TJS2，只让官方脚本类
// 能真正继承、实例化，从而把下一批缺口逼出来。它**不画菜单、不接受点击、
// 没有原生窗口句柄**，`.click()` 也不会真的执行命令（KAGMenuItem 自己会调
// 宿主 Scripts.eval / 回调函数，这部分在子类里）。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：不要用 `...` 变参定义，也不要把 `invalidate`
// 之类对象关键字当函数名 —— 任何一个都会让整个 shim 语法错误、连带类装不上。

class Menu
{
	var owner;
	var caption = "";
	var children = [];
	var parent;
	var visible = true;
	var enabled = true;
	var accessible = true;
	var autoEnable = false;
	var stopRecur = false;
	var checked = false;
	var radio = false;

	function Menu(own)
	{
		owner = own;
	}

	function finalize() {}

	function add(item)
	{
		children.add(item);
		if (item != void) item.parent = this;
		return item;
	}
	// M91: multilang.tjs 在菜单上调 remove/insert，
	// 官方 Menu 是树节点，要支持插入和移除。
	function insert(a, b)
	{
		var idx, item;
		if (typeof a == "Integer" && typeof b != "undefined") { idx = a; item = b; }
		else if (typeof b == "Integer") { idx = b; item = a; }
		else { idx = children.count; item = (typeof b != "undefined") ? b : a; }
		children.insert(idx, item);
		if (item != void) item.parent = this;
		return item;
	}
	function remove(item)
	{
		for (var i = 0; i < children.count; i++)
		{
			if (children[i] === item)
			{
				children.erase(i);
				if (item != void) item.parent = void;
				return item;
			}
		}
		return void;
	}
	property count { getter() { return children.count; } }

	function clear()
	{
		children = [];
	}

	function click() {}
}

class MenuItem
{
	var owner;
	var parent;
	var caption = "";
	var children = [];
	var visible = true;
	var enabled = true;
	var checked = false;
	var radio = false;
	var group = 0;
	var index = 0;   // M89: 真包 yuzu_system.tjs 读 .index
	var exp = "";

	function MenuItem(own, cap)
	{
		owner = own;
		caption = cap;
	}

	function finalize() {}

	function add(item)
	{
		children.add(item);
		if (item != void) item.parent = this;
		return item;
	}

	function clear()
	{
		children = [];
	}
	// M90: 真包 sysscn/advancedmenu.tjs 调 .insert()，
	// 官方 MenuItem 是树节点，要支持插入和移除。
	function insert(a, b)
	{
		var idx, item;
		// 官方有两种调用形式：insert(item) 追加，insert(index, item) 插入
		// 三种调用都要接：insert(item) / insert(index,item) / insert(item,index)
		if (typeof a == "Integer" && typeof b != "undefined") { idx = a; item = b; }
		else if (typeof b == "Integer") { idx = b; item = a; }
		else { idx = children.count; item = (typeof b != "undefined") ? b : a; }
		children.insert(idx, item);
		if (item != void) item.parent = this;
		return item;
	}
	function remove(item)
	{
		for (var i = 0; i < children.count; i++)
		{
			if (children[i] === item)
			{
				children.erase(i);
				if (item != void) item.parent = void;
				return item;
			}
		}
		return void;
	}
	property count { getter() { return children.count; } }

	function click() {}

	// KAGMenuItem.onClick 里会 super.onClick(...) 再调自己的 click()。
	function onClick(sender) {}
}
)GALBOXSHIM";

static const char kShimSrc6[] = R"GALBOXSHIM(// GalBoxTimer.tjs — GalBox 自写的 `Timer` 骨架（**非官方**，Milestone 2e-9）
//
// 官方 `Timer` 是 kirikiri2 核心里的原生类（TimerIntf.cpp，绑 Windows
// 消息泵）。KAG 的官方 MainWindow.tjs:337 在构造主窗口时第一句就是：
//     quakeTimer = new Timer(onQuakeTimerInterval, '');
//     add(quakeTimer);
//     quakeTimer.interval = 50;
// run 44046384978（M2e-8）实测的下一缺口正是：
//     Member "Timer" does not exist @ MainWindow.tjs:337
//
// 逐条统计官方 20 个系统脚本对 Timer 的用法，只有下面这些：
//   new Timer(callback, name) —— callback 是函数（也可能为 void）
//   .interval（读/写，单位毫秒；0 表示停止）
//   .enabled（读/写）
//   .capacity（写，MessageLayer.tjs:397）
//   invalidate timer（走 finalize）
// 官方 Conductor.tjs:31 的注释写明：第二参数传空字符串表示用宿主 tick 而非
// 系统定时消息。骨架不做真实计时，只是把属性存下来，让官方脚本继续往下跑。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：不要用 `...` 变参定义，也不要把 `invalidate`
// 之类对象关键字当函数名 —— 任何一个都会让整个 shim 语法错误、连带类装不上。

class Timer
{
	var callback;
	var timerName = "";
	var interval = 0;
	var enabled = false;
	var capacity = 0;

	function Timer(cb, nm)
	{
		callback = cb;
		timerName = nm;
	}

	function finalize() {}

	// 官方语义由 enabled + interval 驱动；这里只保留可写状态，不真的触发。
	function start() { enabled = true; }
	function stop() { enabled = false; }
}
)GALBOXSHIM";

static const char kShimSrc7[] = R"GALBOXSHIM(// GalBoxKAGParser.tjs — GalBox 自写的 `KAGParser` 骨架（**非官方**，Milestone 2e-11）
//
// 官方 `KAGParser` 是 KAG3 里的原生类（KAGParser.cpp，脚本解析器本体：
// 读 scenario、按标签跳转、中断/恢复、状态存取）。run 44049497384（M2e-10）
// 实测的下一缺口是**类定义阶段**（不是实例化阶段）的：
//     Member "KAGParser" does not exist @ Conductor.tjs:13
//     (class BaseConductor extends KAGParser)
//
// 与其他骨架不同：这里在 `extends KAGParser` 求值时就需要类存在，所以文件
// 必须比 Conductor.tjs 更早装载。逐条统计官方 Conductor.tjs 对父类的用法，
// 通过 super 调用的只有下面 8 个成员：
//   KAGParser()（构造）/ finalize() / clear() / assign(src) / store() /
//   restore(dic) / loadScenario() / goToLabel()
// 官方脚本没有直接读 KAGParser 的字段（context/pos 等），全走 super 方法。
//
// 骨架只让 BaseConductor 能继承、实例化并调用这些 super 方法；不真解析
// scenario、不维护标签表、不存取状态。store() 返回空字典（官方返回状态字典），
// 让 `return super.store(...)` 的调用方拿得到东西而不报错。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：方法定义不要用 `...` 变参；`...` 只出现在
// **调用方**（官方 super.xxx(...) 是转发实参），骨架这边用普通形参即可。


// ---------------------------------------------------------------------------
// M68：SystemHook —— 游戏自带系统层的注册口
//
// 真包 `main/custom.tjs` 是这么干的（普查时在 千恋＊万花 的包里读到）：
//     SystemHook.add("title.logo", function(){ ...画 logo... });
//     SystemHook.add("title.start", function(){ ...进游戏... });
// 而真实 sysscn/title.ks 通篇只有 `[syshook name="title.xxx"]`，标签本身
// 不画任何东西 —— 画面全在这些钩子里。以前 `[syshook]` 查的 `kag.sysHooks`
// 没有任何人填充，145 个钩子全落进「未注册」分支，标题页只能靠兜底背景。
//
// 这里给一个真注册口：SystemHook.add 把函数塞进 global.__sysHooks，
// `[syshook]` 优先查这张表。表放 global 上是因为游戏脚本在**另一个
// storage 上下文**里执行（main/custom.tjs），只能靠真全局串起来。
//
// ⚠️ 写法受限：TJS2 里在类方法内读写 `global.xxx` 必须带 global. 前缀，
// 不带会静默失败（M27 踩过）；而 `SystemHook` 这个对象本身要在**顶层**
// 赋值，不能在 KAGParser 的类体里赋 —— 那会变成实例成员。
// ---------------------------------------------------------------------------
class GalBoxSystemHook
{
	// 方法体里别碰 global —— 类方法里读写 global 会静默失败（M27/M68 都踩过，
	// try/catch 全吞，表现就是「调了 add 但表里什么都没有」）。字典在构造时
	// 由顶层代码递进来，方法只动这个成员引用。
	var _tbl = void;
	var _adds = 0;

	function init(tbl)
	{
		_tbl = tbl;
		return 0;
	}
	function add(nm, fn)
	{
		var n = (nm === void) ? "" : ("" + nm);
		if(n == "" || _tbl === void) return 0;
		_tbl[n] = fn;
		_adds++;
		// 同时写一份到 kag.sysHooks。`global` 在不同上下文里指向的是**不同的**
		// 对象（宿主在启动期 exec 的 main/custom.tjs 与系统脚本不在同一条
		// 上下文链上），所以只写 _tbl 的话，宿主侧加载的注册表剧本那头看不见。
		// kag 是真全局，REG 那轮已经验证过跨上下文可见。
		try { kag.sysHooks[n] = fn; } catch(eK) {}
		return 0;
	}
	function remove(nm)
	{
		var n = (nm === void) ? "" : ("" + nm);
		if(n != "" && _tbl !== void) _tbl[n] = void;
		return 0;
	}
	function exists(nm)
	{
		var n = (nm === void) ? "" : ("" + nm);
		if(n != "" && _tbl !== void && _tbl[n] !== void) return 1;
		return 0;
	}
	function count() { return _adds; }
}

try
{
	// ⚠️ 不能写 `if(global.__sysHooks === void)` —— 我们的 TJS2 里读一个
	// **不存在**的成员会直接抛（REG 那轮探针报 Member "__reg" does not exist
	// 就是它），不是返回 void。所以这里无条件建表再赋值，读侧一律包 try。
	var __hookTbl = %[];
	try { global.__sysHooks = __hookTbl; } catch(eHB) {}
	var __sh = new GalBoxSystemHook();
	__sh.init(__hookTbl);
	try { global.SystemHook = __sh; } catch(eHC) {}
}
catch(eSH) {}

class KAGParser
{
	// M2E13_BEGIN
	// M2e-13：官方 Conductor.tjs:350 / AnimationLayer.tjs:266 在构造里给
	// `debugLevel` 赋值（tkdlVerbose / tkdlNone）。TJS2 的类实例**不能**
	// 凭空加成员，赋值会抛
	//     Member "debugLevel" does not exist @ AnimationLayer.tjs:266
	// （run 44057349589 实测，链在 AnimationLayer.tjs 上就断了）。
	//
	// 全项目统计：debugLevel 只有 2 处**赋值**、0 处**读取** —— 它只是官方
	// 从 tTVPKAGDebugLevel 抄下来的调试等级槽位，没有任何行为挂在上面。
	// 因此这里只声明不实现：给它一个可写成员，赋值不再抛异常即可。
	//
	// 为什么不改官方 Conductor.tjs：那是被测对象，改它等于把缺口「改掉」，
	// 后面所有判据都失去意义。缺的东西只能补在 GalBox 侧的骨架上。
	var debugLevel;
	// M2E13_END

	// M129：这是这个包（千恋）读的一个 **native 属性** —— 它来自
	// `others/KAGParserEx.dll`（KAGParserEx，KAG 的扩展解析器 DLL），
	// MainWindow.onConductorReturn 用 `conductor.callStackDepth == 1` 判断
	// 「刚刚回到最外层」。我们载不到那个 DLL，于是这条路每次都会抛
	//     Member "callStackDepth" does not exist
	// 而且它是在**报错流程**里抛的，把真正的异常整个盖掉 —— 千恋的致命
	// 对话框里永远只剩这一句，first.ks:1 的真实错误看不到。
	//
	// 语义近似：KAGParserEx 的 callStackDepth 是「当前场景 nesting 层数
	// +1」（最外层 = 1）。我们的 __callDepth 就是 pending 的 call 栈深度，
	// 加一即可对上。
	property callStackDepth
	{
		getter { return __callDepth + 1; }
	}

	// M129：KAGParserEx 的另一个 native 属性。报错流程里
	// MainWindow 会把「当前行原文」贴进致命对话框（`kag.curLineStr`），
	// 我们这边没有它就是
	//     Member "curLineStr" does not exist
	// —— 又一次把真正的错误盖掉（上一轮被它挡掉的是 first.ks:1 的真实异常）。
	// 语义：返回 curLine 所在那一行的**原始文本**（不含换行）。
	property curLineStr
	{
		getter { return this.__scCurLineStr(); }
	}

	function __scCurLineStr()
	{
		try
		{
			if(typeof __scText != "String") return "";
			var n = __scText.length;
			var p = __scPos;
			if(typeof p != "Integer" && typeof p != "Real") p = 0;
			if(p < 0) p = 0;
			if(p > n) p = n;
			var a = 0;
			var i = 0;
			while(i < p)
			{
				var k = __scText.indexOf("\n", i);
				if(typeof k != "Integer" || k < 0 || k >= p) break;
				a = k + 1;
				i = k + 1;
			}
			var e = __scText.indexOf("\n", p);
			if(typeof e != "Integer" || e < 0) e = n;
			var ln = __scText.substring(a, e);
			if(typeof ln != "String") ln = "";
			return ln;
		}
		catch(e9) { return ""; }
	}

	// M129b：KAGEX 的 Conductor 在**拼错误信息**时会读 `curLineStr`（当前
	// 剧本行的原文），以前这个属性不存在，于是「报错流程本身抛异常」，
	// 真正错在哪一行反而被盖掉（first.ks:1 的对话框里只有
	// Member "curLineStr" does not exist）。官方 KAGParser 是原生类，
	// 这个属性由 C++ 侧给；我们用脚本骨架补一个等价实现。
	property curLineStr
	{
		getter
		{
			var s = __scText;
			if(typeof s != "String") return "";
			var p = __scPos;
			if(typeof p != "Numeric") p = 0;
			if(p > s.length) p = s.length;
			if(p < 0) p = 0;
			var a = p;
			while(a > 0)
			{
				if(s.charAt(a - 1) == "\n") break;
				a--;
			}
			var b = p;
			var L = s.length;
			while(b < L)
			{
				if(s.charAt(b) == "\n") break;
				b++;
			}
			return s.substring(a, b);
		}
	}

	function KAGParser()
	{
	}

	function finalize() {}

	function clear() {}

	function assign(src) {}

	function store()
	{
		// 官方返回状态字典；给空字典让 `return super.store(...)` 拿得到值。
		return %[];
	}

	function restore(dic) {}

	// M2E60_BEGIN —— NOLOADSCEN 负向对照按此标记整段删除
	// M2e-60：官方驱动入口。MainWindow.tjs:2397/2436/2529 都是
	// `conductor.loadScenario(file)`；Conductor.tjs:310 在 override 里
	// `super.loadScenario(...)` 落到本类。官方原生类在这里「打开 scenario
	// 并准备解析」，我们等价成 open(storage)：读全文、reset 位置，下一拍
	// getNextTag 就由剧本内容决定。
	//
	// 没有 storage 实参时（官方无参调用）只清状态、不换文件 —— 与原生类的
	// 「重新解析当前 storage」等价。
	//
	// ⚠️ 开关（M2e-60 实测暴露）：官方 Initialize.tjs:279 在构造完 MainWindow
	// 后直接 `kag.process("first.ks")` —— 一接线就会真的开始播放夹具里的
	// first.ks，而它用的 `bg` 宏属于游戏侧脚本（M3 范围），于是 A 场景会
	// 停在「タグ/マクロ "bg" は存在しません」。M2 的 62 个判据（尤其
	// NOTAG44/45/49 这类删骨架段落的对照）全都建立在「固定队列」上，
	// 不能此刻换语义。所以默认不接管，只有显式置 __scLoadEnabled=1 的
	// 驱动路径（SCNWIRE 探针）才真正打开剧本；M3 把 A 判据换成真剧本后
	// 再把默认值翻成 1。
	var __scLoadEnabled = 0;

	function loadScenario(storage)
	{
		var auto = 0;
		try { if(global.__galboxAutoLoad == 1) auto = 1; } catch(e) { auto = 0; }
		// M57：兼容模式（启动器统一运行时）下**必须**打开真解析。
		// M2e-60 当时默认关闭是对的：那 62 个判据全靠「固定队列」，一开就红。
		// 但那是我们自己的夹具；第三方游戏的剧本只有真解析才有内容 ——
		// 不开的话 getNextTag 会一直发 gp45 那条 `ch text="A"` 的桩，
		// 屏幕上永远是 A（M56 就是这么发现 M50 假通过的）。
		// 用宿主开关而不是全局改默认值：非兼容模式的既有判据一个都不动。
		var compat = 0;
		try { if(GalBoxVisual.ignoreGameSystem() == 1) compat = 1; } catch(e) { compat = 0; }
		if(__scLoadEnabled != 1 && auto != 1 && compat != 1) return void;
		if(typeof storage == "String" && storage != "")
			this.open(storage);
		return void;
	}
	// M2E60_END

	// ⚠️ 这里曾有一个 `function goToLabel() {}` 空存根（M2e-62 之前占位）。
	// TJS2 的类方法**取先定义的那个**，真实实现（M2E62 段）因此永远不生效：
	// 实测 `[jump target=*after]` 里 goToLabel 返回 void → 标签跳转静默失灵。
	// 删掉存根后 M2E62 的实现才是唯一一份。

	// M2E40_BEGIN —— NORESINT 负向对照按此标记整段删除
	// 官方 KAGParser 原生类的 resetInterrupt()：清除中断状态。官方
	// Conductor.tjs 只在 startProcess() 213 行裸标识符调用一次
	// `resetInterrupt();`，不定义、无返回值依赖 ⇒ 父类 KAGParser 的方法。
	// 骨架里给一个空实现即可让调用不抛 Member 错。
	function resetInterrupt() {}
	// M2E40_END

	// M2E41_BEGIN —— NOCURSTOR 负向对照按此标记整段删除
	// 官方 KAGParser 原生类的 curStorage：当前正在解析的 scenario 文件名。
	// 官方 Conductor.tjs:180 在 timerCallback() 的 catch 里裸标识符读它
	//（`"ファイル : " + curStorage + ...`）⇒ 缺失即抛
	//     Member "curStorage" does not exist @ Conductor.tjs:180
	// BaseConductor 自身没有该成员（class BaseConductor extends KAGParser，
	// 官方脚本只在 180 行读、从不写），MainWindow.tjs 那边是
	// `conductor.curStorage` 形式读取 —— 故属父类 KAGParser 的槽位。
	// 骨架给一个空串占位，让异常信息能拼出来而不抛 Member 错。
	var curStorage = "";
	// M2E41_END

	// M2E42_BEGIN —— NOCURLINE 负向对照按此标记整段删除
	// 官方 KAGParser 原生类的 curLine：当前正在解析的 scenario 行号。
	// 官方 Conductor.tjs:180 与 curStorage 在**同一行**里并列出现
	//（`"ファイル : " + curStorage + "   行 : " + (curLine+1)`），
	// 而 TJS2 的字符串拼接从左到右求值 ⇒ 补完 curStorage 后，下一个缺口
	// 就是 curLine@180（行号不变、变量换了）。
	// 官方脚本全仓只在此处读它一次、从不写 ⇒ 父类 KAGParser 的槽位。
	// 骨架给 0 占位，让异常信息能拼出来而不抛 Member 错。
	var curLine = 0;
	// M2E42_END

	// M2E43_BEGIN —— NOGETNEXT 负向对照按此标记整段删除
	// 官方 KAGParser 原生类的 getNextTag()：取下一个 scenario 标签对象。
	// 官方 Conductor.tjs:81 在 timerCallback() 里裸标识符调用一次
	//（`obj = getNextTag();`），全仓只调不定义 ⇒ 父类 KAGParser 的方法。
	//
	// 返回值语义（关键）：官方脚本 91 行紧跟着
	//     if(obj === void) { ... シナリオ終了 ... return; }
	// ⇒ getNextTag() 在没有更多标签时必须返回 **void**，官方才走"结束"分支。
	//
	// M2e-44 起本方法**有状态化**（见下方 M2E44/M2E45 段）：按队列返回
	// tag 对象 —— 首调 clickskip（打通 onTag 分发），第二调 ch（官方文字
	// 表示路径，M2e-45），之后返回 void，官方仍走"结束"分支干净收尾。
	// 链条若无标签可发，下面的 return void; 仍是唯一出口 —— 这行就是
	// M2e-43 判据锁住的语义本体（空 ⇒ void）。
	//
	// TJS2 语义依据（引擎源码实测）：tjsInterCodeGen.cpp 的 `case T_VOID:
	// return 0; // 0 is always void`；ReturnFromFunc() 里 `if(!node)`
	// 无 return 表达式时返回 register #0 = void。写 `return void;` 是
	// 显式版本，与官方脚本里 `return void;` 的写法一致。
	// 判定「本 Conductor 是不是主场景 Conductor」：主场景由 MainWindow 构造，
	// owner 是 MainWindow 且它把自己的 mainConductor 字段指回本实例；
	// AnimationConductor 的 owner 是图层，没有 mainConductor 字段。
	function __isScenarioConductor()
	{
		var r = 0;
		try {
			if(this.owner !== void && this.owner.mainConductor !== void
			   && this.owner.mainConductor === this) r = 1;
		} catch(e) {
			r = 0;
		}
		return r;
	}

	// M2E59_BEGIN —— NOSCNPARSE 负向对照按此标记整段删除
	// M2e-59：真剧本解析第一版。此前 getNextTag() 只会按 gp44/45/49 发三条
	// 写死的标签；这里补上「从 storage 读文本 → 逐字符/逐标签吐 elm」的
	// 最小状态机，让推进由剧本内容决定，而不是由骨架决定。
	//
	// 语义边界（本版有意不做）：
	//   - 只认 4 种输入：`;` 注释、`*label`、`@tag args` 命令、行内 `[tag args]`；
	//   - 普通字符一律「一个字符一个 ch」，与官方 KAGParser 的逐字推进一致；
	//   - 属性只解析 `k=v` / `k="v"`，不求值、不支持 `%[]`；
	//   - 不处理 `[tag]` 打断文本后的续行重排与 `#` 前缀宏。
	var __scText = void;    // open() 读入的全文；void = 没 open 过（走骨架队列）
	var __bgStorage = "";   // M2E61 兼容 bg 标签记录的最后一张背景
	// M3c：诊断/状态一律放实例成员。实测在**类方法里**对 global 写成员会
	// 静默失败（try 吞掉），所以之前几轮诊断位全是 0、bg 也只落在别人身上。
	var __bgCalls = 0;
	// M4t：立绘（fg / fg2 / fg3）。和 bg 同一条路径（getLayerFromElm + loadImages），
	// 只是默认层名不同 —— 真实 galgame 没有立绘就没法玩，而 `[fg]` 不在官方
	// handler 表里（和 bg 一样是游戏侧写法）。
	var __fgCalls = 0;
	var __fgStorage = "";
	// M4v：TJS2 的 String **没有 split / lastIndexOf**（实测 `lastIndexOf`
	// 直接抛 Member does not exist，被 catch 吞掉后整个拼合静默失败）。
	// 这里用 indexOf + substring 手写，注意 sep 必须是非空字面量（空串取
	// .length 会 SIGSEGV）。
	function __fgSplitSep(src, sep)
	{
		var out = [];
		if(src == "") return out;
		var pos = 0;
		var w = sep.length;
		while(true)
		{
			var idx = src.indexOf(sep, pos);
			if(idx < 0) { out.push(src.substring(pos)); break; }
			// ⚠️ TJS2 的 substring(start, length) 第二参是**长度**，不是结束下标
			// —— 按结束下标切会整段错位（实测 storage 名后面挂出一串 tab）。
			out.push(src.substring(pos, idx - pos));
			pos = idx + w;
		}
		return out;
	}

	function __fgLastSlash(src)
	{
		var last = -1;
		var pos = 0;
		while(true)
		{
			var idx = src.indexOf("/", pos);
			if(idx < 0) break;
			last = idx;
			pos = idx + 1;
		}
		return last;
	}

	// M4v：真实立绘拼合（fgimage 层表 + 每层一张 WebP）
	var __fgSubLayers = [];
	// M13 结论：官方的 timerCallback 是个同步 for(;;)，一次调用就把整个剧本
	// 跑完（267 帧）。「本帧到此为止」要靠 handler 返回 -4 并由 oneshot 在下
	// 一次 tick 重触发，而同步泵里 oneshot 不会重触发 —— 所以点击节奏只能
	// 在真机上验，宿主侧验不了。这条结论写在这里，省得下一轮又去试。
	var __fgMounted = 0;
	var __fgSkipped = 0;
	var __fgRows = 0;
	var __fgCanvasW = 0;
	var __fgCanvasH = 0;
	var __fgSpriteTried = 0;
	var __fgErrCode = 0;
	var __fgScale = 0;
	// M4x：dress/face 选中的层名（"|" 拼接，判据直接读）
	var __fgPicks = "";
	var __fgPickCount = 0;
	// M10：立绘层复用池。TJS2 类实例**读未声明属性会抛 Member does not exist**，
	// 所以新加的成员必须在这里声明（`=== void` 判空之前就已经崩了）。
	var _fgSlots = void;
	// M301：立绘层池必须**按角色槽**分开。以前只有一份池，第二个人进来就
	// 复用第一个人那三层（连父子关系都没换），结果是：第二个人的身体画进
	// 第一个人的窗口，第一个人的刘海/表情被 forceVisible(0) 收掉 —— 实拍
	// 两个人同屏时，一个身体都没有，只剩一张脸贴在左上角。
	var _fgSlotPools = void;
	var __fgPoolSlots = 0;
	// M4u：三个立绘层自建后必须保活
	var _fgLayer = void;
	// M14：剧情分段进料（「点一下走一句」）。kag.process 是同步跑到底的，
	// 只能由宿主按句切片；这里记进度与调用数。
	var _scnActive = 0;
	// M17：语音（每句一条）。只记「真喊了哪条 storage」，播放归平台混音器。
	var _voiceCalls = 0;
	var _voiceStops = 0;
	var _voicePlaying = "";
	var _bgmPlaying = "";
	// M19：转场观测（换场次数 / 最后一次的时长与方法）。
	// M20：标题按钮壳。真 title.ks 里没有任何可见按钮 —— 按钮是游戏侧的
	// AGSEventButton 类画出来的，而那些脚本不在官方核心包里。于是真机第一屏
	// 是「有背景、有 logo、没入口」。这里自己补一个「开始游戏」按钮块，
	// 点击后拉起 start.ks（和 sysjump to=game 同样的效果）。
	var _titleBtnReady = 0;
	var _titleBtnPressed = 0;
	var _titleBtnErr = "";
	var _titleBtnLayer = void;
	var _titleBtnX = 0;
	var _titleBtnY = 0;
	var _titleBtnW = 0;
	var _titleBtnH = 0;
	// M23：第二个按钮「继续游戏」（只在有存档时存在）+ 点击落到哪个按钮。
	// 触点语义只能在 TJS 里定义一次 —— 画按钮和判命中必须用同一组矩形。
	var _titleBtn2Ready = 0;
	var _titleBtn2Layer = void;
	var _titleBtn2Y = 0;
	var _tapChoice = "";
	var _titleContinueCalls = 0;
	var _titleContinueErr = "";
	var _transCalls = 0;
	var _transMs = 0;
	var _transMethod = "";
	var _scnSegCalls = 0;
	var _scnSameBegins = 0;
	// M262：场景链（scn/scenelist.scn）。-1=还没加载，0=加载失败，1=就绪。
	var _flowOk = -1;
	var _flowList = null;
	var _flowIdx = 0;
	var _flowCurStorage = "";
	var _flowCalls = 0;
	var _flowAdv = 0;
	var _flowErr = "";
	var _scnSegEnd = 0;
	var _scnSegErr = "";
	var _fgLayer2 = void;
	// M47：每层现在站着谁（角色键）。`.scn` 的 [fg] 不带 layer 属性，
	// 全靠这个表把「换表情」和「换人」区分开。
	// M49：章节回览
	var _chapOpen = 0;
	var _chapLayer = void;
	var _chapX = 0; var _chapY = 0;
	var _chapW = 520; var _chapH = 408; var _chapRowH = 32; var _chapTop = 48;
	var _chapCount = 0;
	var _chapStor = [];
	var _chapName = [];
	var _chapActs = 0;
	var _chapLast = -1;
	var _chapNode = -1;
	var _chapCur = -1;
	var _chapDbg = "";
	var _fgKeys = void;
	var _fgTwoHits = 0;
	var _fgSlotUsed = 0;
	var _fgLayer3 = void;
	var __fgLoads = 0;
	var __fgCalls2 = 0;
	var __fgCalls3 = 0;
	var __fgErrs = 0;
	var __fgErrMsg = "";
	// M3h：真实首屏标签面的消费计数（linemode/textwrite/skip/syshook/emb/call…）
	var __compatNoops = 0;
	// M3i：if/else/endif 流程控制
	var __ifCalls = 0;
	var __ifSkips = 0;
	var __ifErrs = 0;
	var __ifErrMsg = "";
	var __ifActive = 0;
	// M3j：调用栈与流程计数
	var __callStackDic = %[];
	var __callDepth = 0;
	var __callCalls = 0;
	var __retCalls = 0;
	var __callErrs = 0;
	var __callErrMsg = "";
	var __jumpCalls = 0;
	// M3l：真实 first.ks 尾部是 *reset → [jump target=*first]，没有循环保护时
	// 解析永远走不到 end（一次 [s] 就回头重跑）。这里按「跳转总次数」设上限：
	// 超了就记账并把自己推到文本末尾，让 getNextTag() 正常收尾。
	// M4s：**上限只防死循环，不拦正常剧情**。原来按「跳转总次数 8 次」硬停 ——
	// 真实剧本里 jump 是常规手段（分支、公共尾部、*wait 回环），播到第 9 次
	// 就整段停掉，等于剧情走不过去。现在两条线：
	//   ① 同一 (storage,target) 连续重复 >= 5 次 → 认为在绕圈；
	//   ② 总次数 512（极端兜底，防止探针把引擎跑飞）。
	// M129d：`[sceneplay]` / `[next]` 共用的「装载编译剧本并开播」。
	// 原样搬自 sceneplay handler，只把 storage 变成参数 —— 两条入口必须走
	// **同一段**代码，否则存档/历史/章节回览会在其中一条上失灵。
	// M129d：storage 名 → 磁盘上真实存在的剧本文件。
	// 真包的真身是 `scn/<图鉴名>.ks.scn`（图鉴名自己不带扩展名），
	// 也兼容 storage 直接写了 .ks / .scn 的情况。
	function _scnResolve(st)
	{
		if(st == "") return "";
		var cands = ["scn/" + st + ".scn", "scn/" + st, st + ".scn", st];
		var i = 0;
		while(i < cands.count)
		{
			var cp = cands[i];
			var ex = 0;
			try { if(Storages.isExistentStorage(cp) == 1) ex = 1; }
			catch(e0) { ex = 0; }
			if(ex == 1) return cp;
			i++;
		}
		return "";
	}

	// scenelist 里写 `001・アーサー王ver1.07.ks`，运行时 _scnPlayStorage 是
	// `scn/001・アーサー王ver1.07.ks.scn` —— 比之前先归一成「去目录、去 .scn」。
	function _chapKey(st)
	{
		var s0 = "" + st;
		var seg = s0.split("/");
		if(seg.count > 0) s0 = seg[seg.count - 1];
		if(s0.length > 4 && s0.substring(s0.length - 4, 4) == ".scn")
			s0 = s0.substring(0, s0.length - 4);
		return s0;
	}

	function _scnBegin(st)
	{
		_scnPlayCalls++;
		if(st != "" && _flowCurStorage == "" && st.indexOf(".scn") < 0)
			_flowCurStorage = st;
		// 分段播放时 Conductor 会重新 open，handlers 字典可能已经被换回
		// KAGEX 自带的那一份（delayrun 这类标签又一次「不存在」）。开播前重装。
		try { __installCompatTags(1); } catch(eRI) {}
		// `[sceneplay]` 不带 storage 时**不是** scenelist（那是章节列表，
		// 解析成 scenes 必失败）。真游戏里此刻要播的就是
		// `tf.start_storage` —— start.ks 的 `*envplay` 段正是这个结构。
		if(st == "" || st == "scn/scenelist.scn")
		{
			try
			{
				if(typeof global.tf == "Object" && global.tf.start_storage !== void)
					st = "" + global.tf.start_storage;
			}
			catch(eS0) {}
			// 还是空就退回「最近一次 next/exit/scenestart 拿到的 storage」。
			// 真包 *envplay 段 `[sceneplay]` 无参，靠的就是这个上下文。
			if(st == "" && _nxtStorage != "") st = _nxtStorage;
		}
		var hitp = _scnResolve(st);
		if(hitp != "") st = hitp;
		// M293：章节回览要用「现在播到哪一章」，在这里统一记一次。
		if(st != "") _flowCurStorage = st;
		else
		{
			// M129d：真包的图鉴名是 CJK（「001・アーサー王ver1.07.ks」），
			// `Storages.isExistentStorage` 对这类名字不保证命中。没有扩展名时
			// 直接按真包布局拼出真实路径，交给宿主自己读 —— 读不到时它会
			// 打出「哪个 storage、什么原因」，比在这里静默空转强。
			// 真包布局是**固定**的：图鉴名 `001・アーサー王ver1.07.ks`
			// → 真实字节码 `scn/001・アーサー王ver1.07.ks.scn`。
			// 只要不是已经是 .scn，就一律按这个规则拼（`.ks` 尾也要拼，
			// 因为真文件名是 `xx.ks.scn`）。
			var tl4 = "";
			if(st.length > 4) tl4 = st.substring(st.length - 4, 4);
			if(st != "" && tl4 != ".scn") st = "scn/" + st + ".scn";
		}
		// M260：**重入闸**。真包 `start.ks` 的 `*envplay` 段以
		// `[exit storage="start.ks" target="*gameend_title"]` 收尾，字面值就是
		// 它自己；`exit` 一看到「不是当前剧本」就又 `_scnBegin(start.ks)`，
		// 于是 begin 自己 → exit 自己 → begin 自己……实测一帧内 4 506 次，
		// 永远走不到正文。同一个 storage 连续重开超过 3 次直接拒绝。
		if(st == _scnPlayStorage)
		{
			_scnSameBegins++;
			// M283：**本章已经播进去一段了就不许从头重开**。真包每章内部用
			// `[jump]` 收束，宿主把「跳不动」当成章尾时，flow 会挑回同一本
			// → 玩家看到剧情突然回到章节开头重播（进度倒退几十句）。
			// 现在改成：已经在正文里 → 这一本算播完，直接换下一本。
			if(_scnSegCalls > 5 && _scnInChapter == 1)
			{
				_scnLoopGuards++;
				_scnPlayErr = "loop-guard:" + st;
				_scnInChapter = 0;
				return _scnFlowNext();
			}
			if(_scnSameBegins > 3) { _scnPlayErr = "reload-guard:" + st; return 0; }
		}
		else _scnSameBegins = 0;
		_scnPlayStorage = st;
		_scnBeginLog = (_scnBeginLog == "") ? ("[" + st + "]")
			: (_scnBeginLog + "[" + st + "]");
		if(_scnBeginLog.length > 400)
			_scnBeginLog = _scnBeginLog.substring(_scnBeginLog.length - 400, 400);
		var len = -1;
		try { len = GalBoxVisual.loadScnScript(st); }
		catch(e1) { _scnPlayErr = "" + e1.message; }
		if(len > 0)
		{
			_scnPlayOk++;
			_scnPlayLen = len;
			_scnActive = 1;
			_scnInChapter = 1;
			// 开播即「读过」：章节回览据此区分可跳/不可跳。
			try { GalBoxVisual.markStorageRead(_chapKey(st)); } catch(eMSR) {}
			_scnSegCalls = 0;
			_scnSegEnd = 0;
			try { __menuButton(); } catch(eMB) {}
			try { _scnSegPlay(); } catch(eSP) { _scnSegErr = "begin:" + eSP.message; }
			return 1;
		}
		try { _scnPlayErr = "" + GalBoxVisual.scnPlayError(); }
		catch(e3) {}
		return 0;
	}

	// M4y：剧情入口。真实 start.ks 用 `[sceneplay]` 把控制权交给编译剧本
	// （.scn）—— 45 188 句对白全在 .scn 里，.ks 只是系统页面。
	// ⚠️ 单下划线，不用 `__`：TJS2 的 `__` 私有成员**按类隔离**，探针从外面
	// 读 `kag.mainConductor.__scnPlayCalls` 会直接撞 Member does not exist。
	var _scnPlayCalls = 0;
	var _scnInChapter = 0;   // M283：本章是否已在播（防「章尾跳回章首重播」）
	var _scnLoopGuards = 0;  // M283：被挡下的「本章重开」次数（诊断用）
	var _scnPlayOk = 0;
	var _scnPlayLen = 0;
	var _scnPlayStorage = "";
	var _scnPlayErr = "";
	// M129d：`[next storage="…"]` —— 真游戏进剧情的**唯一**入口。
	// scenario/start.ks 的 `*jump` 段是：
	//     [next storage=&tf.start_storage target=&tf.start_target]
	// 而 tf.start_storage 是「001・アーサー王ver1.07.ks」这种**不带扩展名**的
	// 图鉴名，真正的字节码在 `scn/<同名>.ks.scn` 里。此前我们没有 next 这个
	// handler，它落进「未知标签」兜底被静默吃掉 —— 于是标题页按下去、
	// 剧本一号文件也读到了，正文却一句都没播（textOps=0 的最后一道门）。
	var _nxtCalls = 0;
	var _nxtOk = 0;
	var _nxtErrs = 0;
	var _nxtErrMsg = "";
	var _nxtStorage = "";
	var _nxtResolved = "";
	var _nxtTried = "";
	var _scnBeginLog = "";
	var _nxtLog = "";
	var __ifPathOk = 0;
	// M129d 诊断：最后一个被派发的标签（真包「谁把 class 读炸」只能靠它定位）
	var _dbgTag = "";
	var _dbgTagLine = 0;
	var _dbgTagCount = 0;
	var _dbgTrace = "";
	var __scnTimeCalls = 0;
	var __macPreloaded = 0;
	var __macPreloadCount = 0;
	var __setCalls = 0;
	var __setDel = 0;
	var __setEval = 0;
	var __setErr = "";
	var __setTfStart = "";
	// M129e：KAGEX 的 Conductor 里有一张「这些标签算等待」的表 `waitTags`
	// （官方 KAGParser 自带）。真编译剧本每句对白末尾的 `[s]` 一走，
	// KAGEX 的 wait 逻辑就读它 —— 我们没有这个成员，
	// `Member "waitTags" does not exist` 会被当成致命错误盖掉当前行。
	// 语义按官方：值 = 1 的标签在 skip 时可以被跳过。
	var excommands = %[];
	var __jumpLimit = 512;
	var __jumpTotal = 0;
	var __repeatTg = "";
	var __repeatStreak = 0;
	var __repeatLimit = 5;
	var __loopGuarded = 0;
	// M3l：跨 storage call 实际读进来的那一份（真剧本是 version.ks）
	var __callStorageLast = "";
	// M3m：sysjump 真实现。真实 first.ks 靠 `[sysjump from="first" to="title"]`
	// 切到标题页走掉 —— M3l 之前它只是记录型空操作，所以只能靠循环保护硬停。
	var __sysjumpCalls = 0;
	var __sysjumpLoads = 0;
	var __sysjumpErrs = 0;
	var __sysjumpErrMsg = "";
	var __sysjumpTo = "";
	var __sysjumpCondSkips = 0;
	var __sysjumpCondErr = "";
	var __jumpErrs = 0;
	var __jumpErrMsg = "";
	var __embCalls = 0;
	var __embErrs = 0;
	var __embErrMsg = "";
	// M4c：emb 的「成功」必须单独可数。此前只有 __embErrs，
	// 于是「eval 静默成功但什么都没发生」和「eval 压根没跑」无法区分 ——
	// 真实 first.ks 的宏载入正是靠 emb 里的 createCallConfigFile()，
	// 一旦该函数不存在，整份宏就没载入，而当时的判据完全看不见。
	var __embEvalOk = 0;
	var __embSkipExp = 0;
	// ⚠️ 实测结论：TJS2 抛出的 e.message 在「函数不存在」这类情况下是
	// 通用串 `Unknown failure : FFFFFFFF`，**不含出错的表达式**。
	// 所以失败现场必须自己记 —— 记不下这一条，真实剧本里
	// `createCallConfigFile(...)` 挂掉时就完全无从定位。
	var __embErrExp = "";
	// M4d：syshook 真语义。真实 title.ks 整篇只有 syshook + sysjump，
	// 画面全部由 syshook 绑定的函数画出来 —— 空操作等于黑屏。
	// 官方 KAG3 core **没有** syshook（getHandlers 里没有），它是游戏侧
	// 扩展，注册方式未知；所以这里先做到「查表 + 命中就调 / 未命中就记账」，
	// 把「哪些 hook 没人注册」变成可读的清单（M4d 的实际产出）。
	var __syshookCalls = 0;
	// M70：游戏自带系统层 main/custom.tjs 的加载状态（0=没试过）。
	var __gameSystemLoaded = 0;
	var __gameSystemTried = 0;
	var __gameSystemOk = 0;
	var __gameSystemErr = "";
	var __syshookHits = 0;
	var __syshookMiss = 0;
	var __syshookErrs = 0;
	var __syshookErrMsg = "";
	var __syshookLast = "";
	var __syshookNames = "";
	// M4e：sysjump 的目录解析。真实目标分布是 sysscn 21 / main 8 / scenario 5，
	// 而此前只会拼 "scenario/<to>.ks" —— 除极少数外全都解不到，
	// 16 个系统页面一个都进不去。这里按真实优先级逐个试，并记录命中的路径。
	var __sysjumpTried = "";
	// M4g：真实 title.ks 里被我们接住的标签记录（诊断用）
	var __titleTags = "";
	// M4h：清屏真实现的可观测面
	var __clearCalls = 0;
	var __clearOk = 0;
	var __clearErrMsg = "";
	var __sysinitCalls = 0;
	var __syscurrentCalls = 0;
	// M244：addSysScript 表 + 统计
	var __sysScripts = %[];
	var __sysScriptAdds = 0;
	var __sysScriptJumps = 0;
	var __sysScriptLast = "";
	var __initCalls = 0;
	var __selectCalls = 0;
	// M26：选项菜单。TJS 侧拿不到 [select] 的无名属性（elm.count 恒 0、
	// 下标探测返回 void、TJS2 又没有 for-in），所以参数由宿主从剧本原文里
	// 切出来，这边只按序号取。详见 HostBridge 的 loadSelectArgs。
	var __selectMenus = 0;
	var __selectArgs = 0;
	var __selectGroups = 0;
	var __selectErrs = 0;
	// M26 调试：标签轨迹（每次 __scTag 追加名字，供 SELTRACE 观测）。
	var __tagTrace = "";
	var _selActive = 0;
	var _selCount = 0;
	// M184g：`[link target=*label]` 收集到的菜单项目标。KAG3 的链接菜单不在
	// 宿主选项表里（`_selCount` 为 0），所以这里单独记一份，`[end_select]`
	// 时自动选第一项 —— 真机上玩家点哪一项由坐标命中决定，这里只是让
	// 「不点也能走」的自测/自动推进路径能跑到底。
	// M184：KAG3 标签消费总开关（0 = 全部交回官方，用于对照/回归）。
	// M184：KAG3 标签消费的按位开关（0 = 全交回官方；真机默认全开）。
	// 位：wt 1 / trans 2 / stoptrans 4 / backlay 8 / layopt(page=back) 16 /
	//     link 32 / end_select 64 / s 128 / record 256 / history 512 /
	//     current 1024 / nowait 2048 / endnowait 4096
	var __gbK3Mask = 8191;
	var _scLinkTargets = [];
	// 自动推进时的「第几次选」。菜单每次只选第一项会形成 目录→章节→目录 的
	// 死循环（同一屏反复重画，句数永远涨不上去）；真机上玩家是逐项点的。
	var _scLinkPickSeq = 0;
	// `[s]` 只有紧跟在「菜单已自动选完」之后才消费 —— 否则会把标题页的
	// 「等点击继续」也吞掉，续游链直接断（REALSCNTAP 的 137 位掉到 30 位）。
	var _scMenuJustPicked = 0;
	var _selOrd = 0;
	var _selStorage = "";
	var _selTexts = null;
	var _selTargets = null;
	var _selLayer = null;
	var _selPicks = 0;
	var _selErr = "";
	var _selFirst = "";
	var _selLastPick = "";
	var _selChooseRet = -2;
	// M27：游戏内菜单（剧情里能存能读，不只是标题页）。
	var _menuOpen = 0;
	var _menuBtnReady = 0;
	var _menuBtnLayer = null;
	var _menuPanelLayer = null;
	var _menuBtnX = 0;
	var _menuBtnY = 0;
	var _menuBtnW = 72;
	var _menuBtnH = 40;
	var _menuPanelX = 0;
	var _menuPanelY = 0;
	var _menuPanelW = 360;
	// M49：菜单 9 → 10 行（多一行「章节回览」）
	var _menuPanelH = 472;
	var _menuItemH = 44;
	// M35：快进。打开时把宿主的 idle pump 拨到「自动推进」档
	// （global.__galboxAutoAdvance = 1，宿主那侧一次 ExecScript 会跑到
	// beatMax=20000 拍），玩家点一下就能把一大段剧情推过去，而不是一句一停。
	// 到选项、到段尾、或再点一次「快进」就关掉。
	var _fastOn = 0;
	// M38：自动模式。原版「Auto」不是快进 —— 每句停一会儿，看完自己走。
	// 宿主没有自己的时钟节拍，读的是 GalBoxVisual.nowMs()（steady_clock）。
	var _autoOn = 0;
	var _autoLastMs = 0;
	var _autoGap = 1500;
	var _autoTicks = 0;
	var _autoDbg = "";   // M38 诊断：开关/被挡/距上次毫秒/导体状态
	// M39：设置面板。原版能调「自动速度」和「字号」，这里也一样。
	var _setOpen = 0;
	var _setLayer = null;
	var _setX = 0;
	var _setY = 0;
	var _setW = 420;
	var _setH = 176;
	var _setRowH = 44;
	var _fontSize = 24;
	var _setGapIdx = 1;
	// M41：快进被「未读剧情」拦下的次数
	var _fastStopped = 0;
	// M45：历史面板点行跳转
	var _histStart = 0;
	var _histJumps = 0;
	var _histJumpNode = -1;
	// M42：读档后把背景重新支起来（黑屏读档 = 玩家以为坏了）
	var _lastBgShown = "";
	var _lastBgmShown = "";
	var _lastFgShown = "";
	var _lastFgDress = "";
	var _lastFgFace = "";
	var _restoreFgAppl = 0;
	var _restoreFgStorage = "";
	var _restoreBgAppl = 0;
	var _restoreBgmAppl = 0;
	var _restoreBgmStorage = "";
	var _restoreBgStorage = "";
	var _restoreErr = "";
	// M40：快速存读档（专用槽 9）。只记次数与光标，不弹面板。
	var _quickSaves = 0;
	var _quickLoads = 0;
	var _quickCursor = -1;              // 0=1.0s 1=1.5s 2=2.5s（默认 1.5 与 _autoGap 对齐）
	// M30：回想面板（所有已读过的句子，最近 12 行，往上翻）。
	var _histOpen = 0;
	var _histLayer = void;
	var _histScroll = 0;
	var _histShown = 0;
	var _histLines = 0;
	var _histX = 0;
	var _histY = 0;
	var _histW = 560;
	var _histH = 520;
	var _histRowH = 36;
	var _histFirst = "";
	// M31：槽位选择面板（剧情菜单里的存档/读档不再只能写槽 0）。
	var _slotOpen = 0;
	var _slotMode = 0;
	var _slotLayer = void;
	var _slotX = 0;
	var _slotY = 0;
	var _slotStamps = "";   // M37：三槽时间戳（; 拼），进诊断串
	var _slotLineMask = ""; // M37：三槽「有摘要」位掩码
	var _slotW = 480;
	var _slotH = 176;
	var _slotRowH = 44;
	var _menuSlot = -1;
	var _slotMarks = "";
	var _histDump = "";
	var _menuSaves = 0;
	var _menuLoads = 0;
	var _menuSaveCursor = -1;
	var _menuLoadCursor = -1;
	var _menuErr = "";
	var _menuLastAct = "";
	var _selX = 0;
	var _selY = 0;
	var _selW = 0;
	var _selH = 0;
	var _selGap = 0;
	var __stopbgmCalls = 0;
	var __stopvideoCalls = 0;
	var __videoCalls = 0;
	var __sysjumpResolved = "";
	var __syshookMissList = "";
	// M4i：兜底渲染的可观测面
	var __syshookFallbackHits = 0;
	var __syshookFallbackLast = "";
	var __syshookFallbackErr = "";
	// M4l：标题页的 pimg 视觉（UI-PSD 容器 + WEBP 块）是否真的挂上去了。
	var __pimgTried = 0;
	var __pimgOk = 0;
	var __pimgErr = "";
	// M4m：logo 独立一层（挂在 base 之上），这样背景与 logo 不再互相覆盖。
	var __logoOk = 0;
	var __logoErr = "";
	var __logoW = 0;
	var __logoH = 0;
	// M4m：**必须保活**。Layer.finalize() 会 removeLayer(_gid)，局部变量
	// 一被 GC 回收，刚建好的 logo 层就从场景图里消失了（loadPimg 明明成功、
	// 快照里却查不到层的根因）。
	var __logoLayer = void;
	var __compatLast = "";
	var __openCalls = 0;
	var __tagCount = 0;
	var __firstTag = "";
	// M129f：正文逐字 `ch` 标签的发出计数（见 __scRawTag 的 ch 分支）。
	var __chCount = 0;
	var __chLast = "";
	var __nextCalls = 0;
	var __placeEmpty = 0;
	var __noExist = 0;
	var __readEmpty = 0;
	// M3d：真实后端调用记账（兼容标签从「只记状态」升级为「真调官方 handler」）
	var __bgLoads = 0;
	var __bgW = 0;
	var __bgH = 0;
	var __bgLoadErrs = 0;
	var __bgErrMsg = "";
	var __bgmCalls = 0;
	var __bgmErrs = 0;
	var __bgmErrMsg = "";
	var __bgmPlaying = "";
	var __seCalls = 0;
	var __seErrs = 0;
	var __seErrMsg = "";
	var __sePlaying = "";
	var __scPos = 0;        // 当前字符位置

	// ⚠️ 两条实测得来的硬约束（run 46362856198 的 REALPLAY 段错误）：
	//   1) 官方 `kag.process("first.ks")` 传的是**裸名**，auto path 在
	//      Storages 层解析；直接 isExistentStorage("first.ks") 是 false。
	//      先 getPlacedPath() 拿真实路径，再读。
	//   2) TJS2 的空串是**空指针字符串**：只要把 "" 存进 __scText，
	//      `__scText.length` 就 SIGSEGV（GetStringProperty 里 s->GetLength()）。
	//      所以读不到内容时 __scText 必须保持 void，绝不能落成 ""。
	function open(storage)
	{
		curStorage = storage;
		__scText = void;
		__scPos = 0;
		curLine = 0;
		__scStackLen = 0;
		var st = storage;
		__openCalls++;
		__jumpTotal = 0;
		__loopGuarded = 0;
		__installCompatTags(1);
		// M129d：宏表预载（scenario/macro.ks）。必须在正文开始前完成。
		try { __scPreloadMacros(); } catch(ePM) {}
		// M3d：GalBox 音频后端只有 Wave（libopus + stb_vorbis）。官方 Config 的
		// `type` 在部分夹具/合成脚本里会残留成 MIDI，BGM 就会 new KAGMIDISoundBuffer
		// 并去查 .mid；MIDI 骨架没有真正播放面，整条 bgm 静默失效。
		// 这里一次性切到 Wave。⚠️ 不能用 changeDevice：它先 `invalidate buf1`，
		// 要求 MIDI 缓冲有 finalize，实测报 `Member "finalize" does not exist`；
		// 直接改 type + createBuffers 更稳（本地实测 init=MIDI → set=Wave →
		// play=[bgm/tone.ogg]）。
		try
		{
			if(this.owner !== void && this.owner.bgm !== void && this.owner.bgm.type != "Wave")
			{
				this.owner.bgm.type = "Wave";
				this.owner.bgm.createBuffers();
			}
		}
		catch(e) {}
		try
		{
			var placed = Storages.getPlacedPath(storage);
			if(typeof placed == "String" && placed != "") st = placed;
			else __placeEmpty++;
		}
		catch(e) {}
		try
		{
			if(Storages.isExistentStorage(st))
			{
				var body = Storages.readText(st);
				if(typeof body == "String" && body != "") __scText = body;
				else __readEmpty++;
			}
			else __noExist++;
		}
		catch(e)
		{
			__scText = void;
		}
		// M57 诊断：open() 到底被调了没有、读到了多少内容。
		// 累进 global.__gbOpenLog（TJS2 里 global. 前缀才写得进），
		// 判据/探针读它的长度就能区分「没 open」与「open 了但读空」。
		try
		{
			global.__gbOpenLog = ((global.__gbOpenLog === void) ? "" : global.__gbOpenLog)
				+ "|" + st + ":" + (__scText === void ? (-1) : __scText.length);
		}
		catch(eLog) {}
		return 1;
	}

	function __scChar()
	{
		if(__scPos >= __scText.length) return "";
		return __scText.substring(__scPos, 1);
	}

	// 读到行尾（不含换行），吃掉换行并推进 curLine；CRLF 的 \r 也切掉。
	function __scToEol()
	{
		var start = __scPos;
		while(__scPos < __scText.length)
		{
			if(__scText.substring(__scPos, 1) == "\n") break;
			__scPos++;
		}
		var line = __scText.substring(start, __scPos - start);
		if(__scPos < __scText.length)
		{
			__scPos++;
			curLine++;
		}
		if(line != "" && line.substring(line.length - 1, 1) == "\r")
			line = line.substring(0, line.length - 1);
		return line;
	}

	// M58：`@iscript` / `[iscript]` 是 KAG 的内嵌 TJS 块 —— 真实包里到处都是
	//（krkrsdl2-kag3-demo 的 snow.ks 第 4 行就是它，整段插件代码写在里面）。
	// 块内是**纯 TJS 源码**，不按标签解析；一直读到 endscript 为止。
	// 原样执行，不塞给 Conductor（官方 handler 表里没有 iscript，
	// 交出去只会得到「タグ/マクロ "iscript" は存在しません」）。
	function __scScriptBlock()
	{
		var startLine = curLine;
		var body = "";
		while(true)
		{
			if(__scPos >= __scText.length) break;
			var l2 = __scToEol();
			var t = l2;
			// 去行首空白再判终止符；块内正文保持原样（JS 对缩进敏感的是格式，不是语义）
			while(t != "" && (t.substring(0, 1) == " " || t.substring(0, 1) == "\t"))
				t = t.substring(1, t.length - 1);
			if(t == "@endscript" || t == "[endscript]" || t == "endscript") break;
			if(body != "") body += "\n";
			body += l2;
			// 逐行推进 curLine 由 __scToEol 负责
		}
		if(body == "") return void;
		try
		{
			Scripts.exec(body, curStorage, startLine);
		}
		catch(eis)
		{
			// 插件出错不该让整个剧本停死：记下来，继续播。
			try { global.__galbox_iscript_err = curStorage + ":" + startLine + " " + eis.message; }
			catch(eis2) {}
		}
		return void;
	}

	// 按空白切参数，引号内不切（`text="a b"` 是一个 token）。
	// ⚠️ TJS2 雷（M2e-59 实测 SIGSEGV）：把空串字面量 `""` 当实参传进函数后，
	// 函数里对形参取 `str.length` 会崩在 GetStringProperty（不是抛异常，是
	// 段错误）。`[l]`/`[r]` 这种无参标签正好走这条路径 —— 所以入口先按
	// 字符串比较拦掉空串，绝不对它取 length。
	function __scSplitArgs(str)
	{
		var out = [];
		if(str == "") return out;
		var cur = "";
		var q = "";
		var i = 0;
		while(i < str.length)
		{
			var c = str.substring(i, 1);
			i++;
			if(q != "")
			{
				cur += c;
				if(c == q) q = "";
				continue;
			}
			if(c == "\"" || c == "'") { q = c; cur += c; continue; }
			if(c == " " || c == "\t")
			{
				if(cur.length > 0) { out.add(cur); cur = ""; }
				continue;
			}
			cur += c;
		}
		if(cur.length > 0) out.add(cur);
		return out;
	}

	// 位置参数 → 属性名。官方 KAGParser 是**原生**实现，每个 tag 都带属性顺序，
	// 所以 `@image * layer=base`、`@bg bg01`、`@call foo.ks` 这类写法合法。
	// 我们的 shim 原来只把位置参数塞进 __args，于是 storage 永远是 void ——
	// 真游戏里「有图也不显示」的一大来源（KAG3 官方 demo 的 first.ks 就是
	// `@image * layer=base`）。这里只映射「第一个位置参数就是 storage」的 tag，
	// 别的 tag（`@wait 100` 之类）一律不碰，避免把数值当路径。
	var __scPosArgNames = %[
		"image" => "storage", "img" => "storage", "pimage" => "storage",
		"freeimage" => "storage", "graphic" => "storage",
		"bg" => "storage", "bg2" => "storage", "fg" => "storage", "fg2" => "storage",
		"ld" => "storage", "call" => "storage", "link" => "storage",
		"se" => "storage", "bgm" => "storage", "wave" => "storage", "movie" => "storage"
	];

	function __scTag(name, args)
	{
		if(name == "image" || name == "img") __imgSeen++;
		_dbgTag = name;
		_dbgTagLine = curLine;
		_dbgTagCount++;
		_dbgTrace = (_dbgTrace + name + ":" + curLine + ",");
		if(_dbgTrace.length > 260)
			_dbgTrace = _dbgTrace.substring(_dbgTrace.length - 260, 260);
		if(__tagTrace == "") __tagTrace = name;
		else if(__tagTrace.length < 200) __tagTrace = __tagTrace + "," + name;
		// M234 诊断：每个 tag 的到达顺序打给宿主（GALBOX_DEBUG_ECHO=1 时可见）
		try { Debug.message("TAG " + name + " @" + curLine); } catch(eTagLog) {}
		// M257：任何一个 tag 之前，只要「标题 UI 被清过」就补一次。
		// 游戏重进 custom.ks 会再跑一遍 [clearlayers]（宿主侧整表删除），
		// 我们挂在 msgon 上的那 12 个按钮层会被抹掉，而且之后没有第二次
		// msgon —— 所以把修复点移到「每条 tag 之前」，一次清一次补。
		try {
			if(kag.mainConductor.__titleDirty == 1 && _titleUiBuilt == 1)
			{
				kag.mainConductor.__titleDirty = 0;
				__titleUiReshow();
			}
		} catch(eTd) {}
		// M129d：标记「这是我们造的标签元素」—— 原生侧见到它就按原版语义
		// 把「没有的属性」当 void（见 tjsObject.cpp 的同段注释）。
		var dic = %["tagname" => name, "line" => curLine, "__gbElm" => 1];
		var toks = __scSplitArgs(args);
		var i = 0;
		while(i < toks.count)
		{
			var tok = toks[i];
			var eq = tok.indexOf("=");
			if(eq < 0)
			{
				dic["__args"] = tok;
			}
			else
			{
				var k = tok.substring(0, eq);
				var v = tok.substring(eq + 1);
				if(v != "" && v.length >= 2)
				{
					var q0 = v.substring(0, 1);
					var q1 = v.substring(v.length - 1, 1);
					if((q0 == "\"" || q0 == "'") && q1 == q0)
						v = v.substring(1, v.length - 2);
				}
				// M129：**属性值可以是表达式**。KAG 的写法是 `&tf.start_storage`
				// / `&f.xxx`，前缀 `&` 表示「把后面的当表达式求值」。以前原样
				// 存成字符串，于是标题页 `[jump storage=&tf.start_storage]`
				// 真的去找一个叫 `&tf.start_storage` 的文件 —— 真包的表现就是
				// curStorage 字面停在 `&tf.start_storage`，游戏永远进不去。
				if(v != "" && v.substring(0, 1) == "&")
					v = this.__scEvalValue(v.substring(1, v.length - 1));
				dic[k] = v;
			}
			i++;
		}
		if(dic["__args"] !== void && dic["storage"] === void)
		{
			var pa = __scPosArgNames[name];
			if(pa !== void)
			{
				var av = dic["__args"];
				if(av == "*")
				{
					// `*` = 取宏调用方的同名属性（官方 KAGParser 语义）
					try { if(__scMp["storage"] !== void) av = __scMp["storage"]; } catch(e) {}
				}
				if(av != "*" && av != "") dic[pa] = av;
			}
		}
		return dic;
	}

	// M3i：把原「产标签」实现改名成 __scRawTag；流程标签（if/else/elseif/
	// endif）在 __scNextTag 这一层就被吞掉并决定跳不跳，绝不交给 Conductor
	// （官方 handler 表里没有它们，交出去就是
	// 「タグ/マクロ "if" は存在しません」）。
	function __scRawTag()
	{
		if(__scText === void) return void;
		while(true)
		{
			if(__scPos >= __scText.length)
			{
				// M2E63：展开体读完就弹回上一层（嵌套宏靠这个栈）
				if(__scStackLen > 0) { __scPopText(); continue; }
				return void;
			}
			var c = __scChar();
			if(c == "\n") { __scPos++; curLine++; continue; }
			if(c == "\r" || c == " " || c == "\t") { __scPos++; continue; }
			if(c == ";") { __scToEol(); continue; }      // 注释
			if(c == "*") { __scToEol(); continue; }      // 标签定义
			if(c == "@")                                  // 命令行
			{
				__scPos++;
				var ln = __scToEol();
				if(ln == "") continue;
				var sp = ln.indexOf(" ");
				// M58：`@iscript` 开块（此块只在无空格时出现，有参数的 iscript 罕见）
				if(sp < 0 && ln == "iscript")
				{
					__scScriptBlock();
					continue;
				}
				if(sp < 0)
				{
					var t0 = __scMacroAware(ln, "");
					if(t0 !== void) return t0;
					continue;
				}
				var t1 = __scMacroAware(ln.substring(0, sp), ln.substring(sp + 1));
				if(t1 !== void) return t1;
				continue;
			}
			if(c == "[")                                  // 行内标签
			{
				__scPos++;
				var body = "";
				while(__scPos < __scText.length)
				{
					var cc = __scText.substring(__scPos, 1);
					if(cc == "]") { __scPos++; break; }
					body += cc;
					__scPos++;
				}
				if(body == "") continue;
				var sp2 = body.indexOf(" ");
				if(sp2 < 0 && body == "iscript")
				{
					__scScriptBlock();
					continue;
				}
				if(sp2 < 0)
				{
					var t2 = __scMacroAware(body, "");
					if(t2 !== void) return t2;
					continue;
				}
				var t3 = __scMacroAware(body.substring(0, sp2), body.substring(sp2 + 1));
				if(t3 !== void) return t3;
				continue;
			}
			__scPos++;
			// M129f：正文是逐字以 `ch` 标签发出的（KAG 的 MessageLayer 一次
			// 处理一个字）。真包跑到 194 段却一个字都没上屏，所以这里必须
			// 有「到底发出去了几个 ch」的硬计数，才能分清是没发出去还是
			// 发出去后没人接。
			__chCount++;
			__chLast = c;
			return %["tagname" => "ch", "text" => c, "line" => curLine];
		}
	}

	// M3i：表达式求值。TJS2 的 eval 接受表达式字符串（KAG 的 exp= 就是它）。
	// 失败绝不抛：真剧本里 exp 会引用游戏自己的全局，缺一个变量不该中断全链。
	function __scEvalExp(exp)
	{
		if(exp === void) return 0;
		var str = "" + exp;
		if(str == "") return 0;
		// ⚠️ TJS2 没有全局 eval（实测 `Member "eval" does not exist`）；
		// 官方脚本一律走 Scripts.eval。留一条 eval 兜底只为别的宿主实现。
		try { return Scripts.eval(str) ? 1 : 0; }
		catch(e1) {}
		try { return eval(str) ? 1 : 0; }
		catch(e) { __ifErrs++; __ifErrMsg = "" + e.message; return 0; }
	}

	// M129：求值并**保留值**（`&` 前缀的属性用）。__scEvalExp 只回真假，
	// 这里要的是字符串/数字本身。
	// M129d：`&tf.start_storage` 这类**简单点路径**直接按全局对象走一遍。
	// 实测 `Scripts.eval("tf.start_storage")` 在真包里返回 void —— 那个求值
	// 上下文看不见全局 `tf`（宏里刚 set 过的值读不回来），于是
	//     [next storage=&tf.start_storage]
	// 拿到空 storage，`scenestart` 也是空，整条「进正文」的链全断。
	function __scGetPath(str)
	{
		var path = __fgSplitSep(str, ".");
		if(path.count == 0) return void;
		var cur = void;
		try { cur = global[path[0]]; } catch(eGP0) { return void; }
		if(cur === void) return void;
		var i = 1;
		while(i < path.count)
		{
			var nx = void;
			try { nx = cur[path[i]]; } catch(eGP1) { return void; }
			cur = nx;
			i++;
		}
		return cur;
	}

	function __scIsSimplePath(str)
	{
		if(str == "") return 0;
		var i = 0;
		while(i < str.length)
		{
			var c = str.substring(i, 1);
			if(!((c >= "a" && c <= "z") || (c >= "A" && c <= "Z")
				|| (c >= "0" && c <= "9") || c == "_" || c == "."))
				return 0;
			i++;
		}
		return 1;
	}

	function __scEvalValue(exp)
	{
		if(exp === void) return "";
		var str = "" + exp;
		if(str == "") return "";
		if(__scIsSimplePath(str) == 1)
		{
			var pv = __scGetPath(str);
			if(pv !== void && pv !== null)
			{
				__ifPathOk++;
				return pv;
			}
		}
		try {
			var r = Scripts.eval(str);
			if(r === void || r === null) return "";
			return r;
		} catch(e1) {
			__ifErrs++;
			__ifErrMsg = "&" + str + ":" + e1.message;
			return "";
		}
	}

	// 跳到同一层的 else / elseif（stopAtElse=1）或 endif（stopAtElse=0）。
	// 跳过期间遇到嵌套 if 就 depth++，endif 就 depth--；只有 depth==0 才认。
	function __scSkipBranch(stopAtElse)
	{
		var depth = 0;
		while(true)
		{
			var t = this.__scRawTag();
			if(t === void) return void;
			var nm = t.tagname;
			if(nm == "if") { depth++; continue; }
			if(nm == "endif")
			{
				if(depth == 0) return void;   // 本层 if 结束
				depth--; continue;
			}
			if(depth == 0 && stopAtElse == 1 && (nm == "else" || nm == "elseif")) return t;
			// 其余（含文本 ch、普通标签）一律丢弃
		}
	}

	// M3j：跨 storage 调用/返回。帧里存「原文本 + 原位置 + 原 storage」，
	// ret 时整体还原 —— 位置必须精确还原到 call 标签**之后**，否则
	// 返回后会重复执行 call 自身。
	function __scPushCall(st)
	{
		var placed = st;
		try
		{
			var pth = Storages.getPlacedPath(st);
			if(typeof pth == "String" && pth != "") placed = pth;
		}
		catch(e) {}
		if(!Storages.isExistentStorage(placed)) { __callErrs++; __callErrMsg = "no:" + st; return 0; }
		var body = Storages.readText(placed);
		if(typeof body != "String" || body == "") { __callErrs++; __callErrMsg = "empty:" + st; return 0; }
		// ⚠️ TJS2 的 Array 没有 removeAt（实测 Member "removeAt" does not
		// exist），用「字典 + 深度计数器」代替，弹栈只减深度、槽位留垃圾。
		__callStackDic["" + __callDepth] = %["text" => __scText, "pos" => __scPos,
			"storage" => curStorage, "line" => curLine];
		__callDepth++;
		__scText = body;
		__scPos = 0;
		curStorage = st;
		__callStorageLast = st;
		curLine = 1;
		return 1;
	}

	function __scPopCall()
	{
		if(__callDepth <= 0) return 0;
		__callDepth--;
		var f = __callStackDic["" + __callDepth];
		__scText = f["text"];
		__scPos = f["pos"];
		curStorage = f["storage"];
		curLine = f["line"];
		return 1;
	}

	function __scNextTag()
	{
		while(true)
		{
			var t = this.__scRawTag();
			if(t === void) return void;
			var nm = t.tagname;
			if(nm == "if")
			{
				__ifCalls++;
				if(__scEvalExp(t.exp) == 1) { __ifActive++; continue; }   // 真分支：往下走
				__ifSkips++;
				var br = this.__scSkipBranch(1);
				if(br === void) return void;                            // 没有 else：整块跳过
				// 命中 else / elseif：elseif 还要再判一次
				if(br.tagname == "elseif" && __scEvalExp(br.exp) == 0)
				{
					var br2 = this.__scSkipBranch(1);
					if(br2 === void) return void;
				}
				else __ifActive++;
				continue;
			}
			if(nm == "else" || nm == "elseif")
			{
				// 走到这里说明上面那个 if 的**真分支**已经执行完 —— 该跳掉
				// 后面的分支，直到本层 endif。
				__ifSkips++;
				this.__scSkipBranch(0);
				continue;
			}
			if(nm == "endif")
			{
				if(__ifActive > 0) __ifActive--;
				continue;
			}
			// M3j：call / ret / jump / emb —— 真剧本的流程骨架。
			if(nm == "call")
			{
				__callCalls++;
				var cst = (t.storage === void) ? "" : ("" + t.storage);
				if(cst != "") this.__scPushCall(cst);
				else { __callErrs++; __callErrMsg = "no-storage"; }
				continue;
			}
			// M58：官方写法是 `[return]`（kag3 的 @call/@return 成对出现），
			// 骨架原来只认 `ret` —— 真实包里 return 一律报
			// 「タグ/マクロ "return" は存在しません」，整条调用链断在这里。
			if(nm == "ret" || nm == "return")
			{
				__retCalls++;
				if(this.__scPopCall() == 0) return void;   // 栈空 = 整条调用链结束
				continue;
			}
			if(nm == "jump")
			{
				__jumpCalls++;
				__jumpTotal++;
				// M129d：`[jump target=*x cond="表达式"]` —— cond 为假时**不跳**。
				// 真包 start.ks 的 `*jump` 段就是靠这条分流：
				//     [jump target=*envstart cond=world_object.playerExecMode ignorewarn]
				// 以前完全忽略 cond，无条件跳到 *envstart，于是下一行
				// `[next storage=&tf.start_storage]`（真正进正文的那一步）
				// 永远走不到；而且同一目标连跳 5 次后触发绕圈保护直接停。
				var cnd = (t.cond === void) ? "" : ("" + t.cond);
				if(cnd != "")
				{
					var cv = 0;
					try { cv = this.__scEvalExp(cnd); } catch(eJC) { cv = 0; }
					if(cv != 1) continue;
				}
				var _rtg = (t.target === void) ? "" : ("" + t.target);
				if(_rtg != "" && _rtg == __repeatTg) __repeatStreak++;
				else { __repeatTg = _rtg; __repeatStreak = 1; }
				if(__jumpTotal > __jumpLimit || __repeatStreak >= __repeatLimit)
				{
					// M4s：真的在绕圈（同一目标连着跳 5 次）或极端兜底。
					// 之前是「总第 9 次就停」—— 真实剧情必然被 8 次上限切死。
					__loopGuarded = 1;
					if(typeof __scText == "String") __scPos = __scText.length;
					continue;
				}
				var tg = (t.target === void) ? "" : ("" + t.target);
				if(tg != "" && tg.substring(0, 1) == "*")
				{
					// ⚠️ 不能走 this.goToLabel()：Conductor 覆写了它（Conductor.tjs:317，
					// 无参 + `super.goToLabel(...)` 转发），这个 build 里转发拿不到返回值
					// （实测 hit=void），跳转静默失灵。改用解析器自己的标签扫描。
					var hit = this.__scLabelPos(tg.substring(1));
					if(typeof hit != "Object") { __jumpErrs++; __jumpErrMsg = "label:" + tg; }
					else { __scPos = hit["pos"]; curLine = hit["line"]; }
				}
				else if(tg != "")
				{
					// 跨文件 jump：不压栈，直接换文本（KAG 的 jump 不返回）
					// 跨文件 jump 不返回：压进去再立刻把深度减回来即可。
					if(this.__scPushCall(tg) == 1) __callDepth--;
				}
				continue;
			}
			if(nm == "emb")
			{
				__embCalls++;
				if(t.exp === void) __embSkipExp++;
				else
				{
					try
					{
						Scripts.eval("" + t.exp);
						__embEvalOk++;
					}
					catch(e3)
					{
						__embErrs++;
						__embErrMsg = "" + e3.message;
						__embErrExp = "" + t.exp;
					}
				}
				continue;
			}
			return t;
		}
	}
	// M2E59_END

	// M2E62_BEGIN —— NOLABELJUMP 负向对照按此标记整段删除
	// M2e-62：标签跳转表。官方 `*label` 定义在剧本里，原生 KAGParser 在
	// goToLabel() 里把读取位置挪到该标签之后。M2E59 段此前只把 `*label`
	// 整行跳过、不记位置，所以 `link target=*yes` / `processCall(file,label)`
	// 这类路径一旦真的发生就无处可跳。
	//
	// 实现选择「扫全文找行首 *label」而不是维护增量标签表：本版剧本总量
	// 只有几百 KB，一次全扫可接受，而且不需要在 open() 之后还要处理
	// 「标签还没解析到」的前向跳转。
	function __scLabelPos(name)
	{
		var i = 0;
		var ln = 0;
		while(i <= __scText.length)
		{
			var e = __scText.indexOf("\n", i);
			if(e < 0) e = __scText.length;
			var body = __scText.substring(i, e - i);
			if(body != "" && body.substring(body.length - 1, 1) == "\r")
				body = body.substring(0, body.length - 1);
			if(body != "" && body.substring(0, 1) == "*")
			{
				var nm = body.substring(1);
				// M129d：真包的标签定义带**行尾竖线**：`*envstart|`、`*start|`。
				// 之前只做「去尾空白」，于是 nm 字面是 "envstart|"，和
				// target=*envstart 永远对不上 —— 真包 4 次 `label:*envstart`
				// 失败、整条剧情链断在 `[jump target=*envstart]` 之后。
				// 竖线是 KAG 的「标签到此为止」记号；注释也一并切掉。
				var bar = nm.indexOf("|");
				if(bar >= 0) nm = nm.substring(0, bar);
				var sem = nm.indexOf(";");
				if(sem >= 0) nm = nm.substring(0, sem);
				// 去掉名字后面的空白（`*yes   ; 注釈` 这种写法）
				var j = 0;
				while(nm != "" && j < nm.length &&
					(nm.substring(j, 1) == " " || nm.substring(j, 1) == "\t"))
					nm = nm.substring(j + 1, nm.length - j - 1);
				if(nm == name)
					return %["pos" => (e < __scText.length ? e + 1 : e), "line" => ln + 1];
			}
			if(e >= __scText.length) break;
			i = e + 1;
			ln++;
		}
		return -1;
	}

	function goToLabel(label)
	{
		if(__scText === void) return -1;
		if(typeof label != "String" || label == "") return -1;
		var hit = __scLabelPos(label);
		if(typeof hit != "Object") return -1;
		__scPos = hit["pos"];
		curLine = hit["line"];
		return 1;
	}
	// M2E62_END

	// M2E61_BEGIN —— NOCOMPATTAG 负向对照按此标记整段删除
	// M2e-61：兼容标签包。官方 KAG3 的 getHandlers()（MainWindow.tjs:4695
	// 起的那个大 %[] 表）**没有 bg / bgm / se** —— 这三条是 KAGEX 与商业
	// 游戏在**游戏侧脚本**里注册的宏，核心包里只有 playbgm/playse/image。
	// 于是 `Initialize.tjs:279 kag.process("first.ks")` 真跑起来后，第一行
	// `[bg storage="bg/room.png"]` 直接撞「タグ/マクロ "bg" は存在しません」
	// （run 46359027684 实测）。
	//
	// 这里在 conductor 的 handlers 字典里补最小实现：只记状态、不真出图
	// （出图属 M1b/M3b 的视觉接线）。安装点选在 getNextTag() 首次调用：
	// 那时 Conductor 构造已完成（handlers 已赋值），而且早于第一个标签派发。
	//
	// handlers 字典是 mainConductor 与 extraConductor **共用**的同一个对象
	// （MainWindow.tjs:398 传的是同一个 tagHandlers），所以只装一次即可；
	// __compatInstalled 做幂等。
	var __compatInstalled = 0;
	// M248：`kag.EMPTY` —— KAG 的「空标签字典」哨兵。
	//
	// 真包 KAGEnvironment.tjs 的 outputEnvTags 结尾是
	//     this._endTrans(taglist, this.EMPTY)
	// 而 `_endTrans` 第一句就是 `arg.taglist`。我们的 kag 缺 EMPTY（MainWindow
	// 的成员整批缺失），gpd 取出来是 void，随后 `void.taglist` 在
	// `_endTrans` 里炸成 `Cannot convert the variable type ((int)13 to Object)`
	// —— 每一次 [endtrans] / [systrans] 都断，标题画面的淡入永远结束不了，
	// 屏幕就一直停在 beginTrans 铺的白幕上（自验帧 fill=1 / imgs=0）。
	// 补一个空字典当哨兵：_endTrans 会看到「没有待处理的标签」，正常收尾。
	try { kag.EMPTY = %[]; } catch(eE0) {}
	// M126 诊断：解析层到底有没有产出过 image 标签（不看 handler，只看解析）。
	// KAG3 官方 demo 整包跑「有字没图」时，用它分辨「解析层没产出」还是
	// 「产出了但没派发/没解码」——以前只能靠猜。
	var __imgSeen = 0;
	// M301：`[image]` 的落点。ScnEngine 把「非立绘的整图」（事件 CG、上下黑边
	// bar、base 层整图）翻成 `[image storage=... layer=...]`，而骨架里**一直
	// 没有这个 handler** → 事件 CG 那几拍是彻底空屏（连失败计数都没有）。
	var _imgLayerNames = void;
	var _imgLayerList = void;
	var __imgLoads = 0;
	var __imgErrs = 0;
	var __imgErrMsg = "";
	// M126 诊断：图层侧 loadImages 的调用/拦截计数（由 GalBoxLayer 写）
	var __liCalls = 0;
	var __liSkipSt = 0;
	var __liSkipGid = 0;
	var __imgFails = 0;
	var __imgErrTxt = "";
	var __imgThrow = "";

	// M2E63_BEGIN —— NOMACRO 负向对照按此标记整段删除
	// M2e-63：宏（macro / endmacro）与展开栈。
	//
	// 官方 KAGParser 是**原生**实现，`macro`/`endmacro` 不在 MainWindow 的
	// getHandlers() 表里 —— run 46363267826 的 REALPLAY 实测停在：
	//     first.ks 行1 タグ l → system/LineBreak.asd 行5 タグ macro
	//     Member "macro" does not exist
	// 也就是 `l`（行クリック待ち）内部会 loadScenario 一个 `.asd`，
	// 而 `.asd` 就是宏定义文件（`@macro name=copyone … @endmacro`，
	// 调用形如 `@copyone x=0`，体内用 `%x` 取参）。
	//
	// 这里补最小语义：
	//   1. `macro name=X` 捕获到 `endmacro` 之前的**原文**，存进 __macroDic；
	//   2. 遇到已定义的宏名，把体内 `%参数` 替换成调用给的实参，整段压栈展开；
	//   3. 展开文本读完自动弹回上一层（嵌套宏天然支持）。
	//
	// ⚠️ 空串雷（M3a 的 SIGSEGV 之后又踩过一遍）：__scText / 展开体一律
	// 不允许是 `""`，否则 `.length` 直接段错误。空宏体不登记。
	var __macroDic = %[];
	// M123：宏展开时的「调用方参数」。官方 KAGParser 是原生实现，会把
	// 调用标签的参数挂成 kag.conductor.macroParams（脚本里的 `mp`），
	// 并且 `*` 这个属性值表示「取调用方同名属性的值」。资源站上的真游戏
	// 大量用 `@image * layer=base` 这种写法（KAG3 官方 demo 的 first.ks 就是），
	// 不实现就只有文字、没有图。
	var __scMp = %[];
	var __scStack = [];
	var __scStackLen = 0;

	function __scReplaceAll(src, pat, rep)
	{
		if(src === void || src == "" || pat === void || pat == "") return src;
		var out = "";
		var i = 0;
		while(i < src.length)
		{
			var p = src.indexOf(pat, i);
			if(p < 0)
			{
				out += src.substring(i, src.length - i);
				break;
			}
			out += src.substring(i, p - i);
			out += rep;
			i = p + pat.length;
		}
		return out;
	}

	// 捕获 `macro` 之后的原文直到 `endmacro` 那一行；返回宏名（失败返回 void）。
	function __scCaptureMacro(args)
	{
		var dic = __scTag("macro", args);
		var nm = dic["name"];
		if(nm === void || typeof nm != "String" || nm == "") return void;
		var start = __scPos;
		var bodyEnd = -1;
		while(__scPos < __scText.length)
		{
			var lineStart = __scPos;
			var line = __scToEol();
			if(line == "@endmacro" || line == "[endmacro]"
			   || line == "@endmacro " || line == "[endmacro] ")
			{
				bodyEnd = lineStart;
				break;
			}
		}
		if(bodyEnd < 0) return void;
		var body = "";
		if(bodyEnd > start) body = __scText.substring(start, bodyEnd - start);
		if(body == "") body = " ";   // 空宏体：给一个空格占位，绝不落成空串
		__macroDic[nm] = body;
		return nm;
	}


	// M129d：**宏表预载**。真包的 `[ゲーム開始 …]` 定义在 scenario/macro.ks，
	// 而 KAGEX 里这份宏是在启动阶段整体注册的（不是像 .scn 那样按需读）。
	// 我们只在**当前剧本正文**里收集 `[macro]`，所以 start.ks 用到的
	// ゲーム開始 一直是「未知标签」被静默吞掉 ——
	//     [eval delete tf.afterstory]
	//     [set name='tf.start_storage' value=%storage]
	//     [exit storage=%storage target="*jump"]
	// 三句一句都没执行，tf.start_storage 永远空，scenestart/sceneplay 拿到空路径，
	// 于是真包永远停在「标题按下去、正文不进」。
	// 注意 TJS2 的 String **没有 lastIndexOf**，从后往前找只能自己扫。
	function __scScanMacros(src)
	{
		if(typeof src != "String" || src == "") return 0;
		var cnt = 0;
		var i = 0;
		while(true)
		{
			var m = src.indexOf("[macro", i);
			if(m < 0) break;
			var lb = src.indexOf("]", m);
			if(lb < 0) break;
			var head = src.substring(m + 1, lb - m - 1);
			var nmv = "";
			var ni = head.indexOf("name=");
			if(ni >= 0)
			{
				var rest = head.substring(ni + 5, head.length - ni - 5);
				var q0 = rest.substring(0, 1);
				if(q0 == "\"" || q0 == "'")
				{
					var qe = rest.indexOf(q0, 1);
					nmv = (qe > 0) ? rest.substring(1, qe - 1) : rest.substring(1, rest.length - 1);
				}
				else
				{
					var sp = rest.indexOf(" ");
					nmv = (sp < 0) ? rest : rest.substring(0, sp);
				}
			}
			if(nmv == "") { i = lb + 1; continue; }
			var em = src.indexOf("endmacro", lb);
			if(em < 0) break;
			var bodyStart = lb + 1;
			var body = (em > bodyStart) ? src.substring(bodyStart, em - bodyStart) : "";
			// 结尾会带上 `[endmacro` 的那个左括号。⚠️ 只能切「**真正的**结尾括号」：
			// 之前是「找最后一个 [」，宏体里最后一句如果本身就是标签（真包
			// ゲーム開始 的最后一句正是 `[exit storage=%storage target="*jump"]`），
			// 那一句就被连根切掉 —— 结果是 tf.start_storage 被 set 了，exit 却没了。
			var be = body.length;
			while(be > 0)
			{
				var lc = body.substring(be - 1, 1);
				if(lc == "\n" || lc == "\r" || lc == " " || lc == "\t") be--;
				else break;
			}
			if(be > 0 && body.substring(be - 1, 1) == "[") be--;
			if(be > 0) body = body.substring(0, be);
			if(body != "") { __macroDic[nmv] = body; cnt++; }
			var rb = src.indexOf("]", em);
			i = (rb < 0) ? (em + 8) : (rb + 1);
		}
		return cnt;
	}

	function __scPreloadMacros()
	{
		if(__macPreloaded == 1) return __macPreloadCount;
		__macPreloaded = 1;
		var cands = ["scenario/macro.ks", "scenario/parsermacro.ks",
			"scenario/replay.ks", "macro.ks"];
		var i = 0;
		while(i < cands.count)
		{
			var cp = cands[i];
			var ex = 0;
			try { if(Storages.isExistentStorage(cp) == 1) ex = 1; }
			catch(eP0) { ex = 0; }
			if(ex == 1)
			{
				var txt = "";
				try { txt = Storages.readText(cp); } catch(eP1) { txt = ""; }
				if(typeof txt != "String") txt = "" + txt;
				if(txt != "") __macPreloadCount += __scScanMacros(txt);
			}
			i++;
		}
		return __macPreloadCount;
	}

	function __scPushText(t)
	{
		if(t === void || t == "") return;
		__scStack[__scStackLen] = %["text" => __scText, "pos" => __scPos,
			"line" => curLine, "storage" => curStorage, "mp" => __scMp];
		__scStackLen++;
		__scText = t;
		__scPos = 0;
	}

	function __scPopText()
	{
		if(__scStackLen <= 0) return;
		__scStackLen--;
		var d = __scStack[__scStackLen];
		__scText = d["text"];
		__scPos = d["pos"];
		curLine = d["line"];
		curStorage = d["storage"];
		// 弹回上一层时，`mp` 也要回到那一层的调用方参数
		__scMp = (d["mp"] === void) ? %[] : d["mp"];
		try { kag.conductor.macroParams = __scMp; } catch(e) {}
	}

	// 去掉一层引号（宏实参可能是 storage="_24_5" 这种形态）。
	function __scStripQuotes(v)
	{
		if(v === void || v.length < 2) return v;
		var q0 = v.substring(0, 1);
		var q1 = v.substring(v.length - 1, 1);
		if((q0 == "\"" || q0 == "'") && q1 == q0) return v.substring(1, v.length - 2);
		return v;
	}

	// 把宏体里「独立的 * 位置参数」换成调用方的 storage。
	// 只认前后都是空白/行尾的 *，避免误伤 exp="a * b" 里的乘号。
	function __scReplaceStar(src, st)
	{
		if(src === void || src == "") return src;
		if(st === void || st == "") return src;
		var out = "";
		var i = 0;
		while(i < src.length)
		{
			var c = src.substring(i, 1);
			if(c == "*")
			{
				var before = (i == 0) ? " " : src.substring(i - 1, 1);
				var after = (i + 1 >= src.length) ? " " : src.substring(i + 1, 1);
				var wb = (before == " " || before == "\t");
				var wa = (after == " " || after == "\t" || after == "\r" || after == "\n");
				if(wb && wa)
				{
					// 注意保留分隔空格：`@image *` → `@image storage="..."`，
					// 漏掉空格会变成 `@imagestorage="..."`（整行被当成标签名）。
					if(out.length > 0) out = out.substring(0, out.length - 1);
					out += " storage=\"" + st + "\"";
					i++;
					continue;
				}
			}
			out += c;
			i++;
		}
		return out;
	}

	// 把宏体里的 `%k` 换成调用实参、`*` 换成调用方的 storage，
	// 并把调用方参数挂成 `mp`（kag.conductor.macroParams）；
	// 返回展开后的文本（保证非空）。
	function __scExpandMacro(nm, args)
	{
		var body = __macroDic[nm];
		if(body === void || body == "") return void;
		var toks = __scSplitArgs(args);
		var inv = %[];
		var out = body;
		var i = 0;
		while(i < toks.count)
		{
			var tok = toks[i];
			var eq = tok.indexOf("=");
			if(eq > 0)
			{
				var k = tok.substring(0, eq);
				var v = __scStripQuotes(tok.substring(eq + 1));
				if(k != "") inv[k] = v;
				out = __scReplaceAll(out, "%" + k, v);
			}
			i++;
		}
		if(inv["storage"] !== void) out = __scReplaceStar(out, inv["storage"]);
		__scMp = inv;
		try { kag.conductor.macroParams = inv; } catch(e) {}
		if(out == "") return void;
		return out;
	}

	// M184：把已收集的链接目标按轮换顺序取一个，变成 `jump`。
	function __scPickLinkTag()
	{
		var pick = "";
		if(_scLinkTargets.count > 0)
		{
			pick = _scLinkTargets[_scLinkPickSeq % _scLinkTargets.count];
			_scLinkPickSeq++;
		}
		_scLinkTargets.clear();
		if(pick == "") return void;
		return %["tagname" => "jump", "target" => pick, "line" => curLine];
	}

	// 返回 tag 对象，或 void 表示「已消费、继续扫」。
	function __scMacroAware(nm, args)
	{
		// M184d：`[wt]`（等过渡结束）在单页模型里就是瞬时完成 —— 这里直接消费，
		// 不交给 Conductor。官方 KAG3 demo（KAG 3.32）实测 `lt=wt` 停死：
		// waitTransition 读的是 MainWindow 自己的 `transCount`，而 KAGLayer 的
		// `++` 打在层上的 `window` 上（两个对象），未 ++ 过时它是 void，
		// `void == 0` 不成立 → 走去 conductor.wait 那条路 → 宿主没有 'trans'
		// 事件 → 永远等不到。我们本来就没有动画时间轴，跳过才是正解。
		// 千恋那条 193 句的路径也走这里，行为等价（它同样不等过渡）。
		// M184g：链接菜单。只收 `target=*label` 的链接（`exp=` 那种是「点一下
		// 执行表达式」，自动选会真的去执行外部动作，不能碰）。`_selCount > 0`
		// 时一律不接 —— 那是 KAGEX `[sel]` 的地盘，宿主已经有选项表。
		if((__gbK3Mask & 32) != 0 && nm == "link" && _selCount == 0)
		{
			var lk = __scSplitArgs(args);
			var li = 0;
			while(li < lk.count)
			{
				var lv = lk[li];
				if(lv.substring(0, 7) == "target=")
				{
					var lt = lv.substring(7, lv.length - 7);
					if(lt != "" && lt.substring(0, 1) == "*") _scLinkTargets.push(lt);
				}
				li++;
			}
			return void;
		}
		if((__gbK3Mask & 64) != 0 && nm == "end_select" && _selCount == 0)
			return __scPickLinkTag();
		// M184h：`[s]`（停止等点击/选择）。KAGEX 的 `_selCount > 0` 分支照旧
		// 交给官方；没有选项表时它就是「点一下继续」，而宿主本来就每拍都在
		// 推进（点击驱动自己会喂段），交给 Conductor 只会让导体停在 mStop
		// 上等一个我们不会发的 select 事件 —— 官方 demo 就是在这里第二次停死。
		// 只有「这一屏收集过链接目标」的 `[s]` 才算菜单等待（替玩家选一项）；
		// 没收集过链接的 `[s]`（标题页点一下继续）一律交回官方 —— 吞掉会把
		// 续游链打断（REALSCNTAP 实测 137 位掉到 30 位）。
		// M260：正文态（`_scnActive == 1`）里的 `[s]` **一律自己消费**。
		// 交给官方会走进 KAGEnvironment 的 entryCommand → checkTrans →
		// addAction，在真 KAGEX 骨架上必抛 `Member "transCount" does not
		// exist`，Conductor.onError 打出「致命的なエラー」并把这一整段剧本
		// 判死 —— 进正文后 17 帧全白、dialogLines 恒 0 的最后一环就是它。
		// 我们的模型本来就是「一拍一段」，不需要 `[s]` 去等点击。
		if((__gbK3Mask & 128) != 0 && nm == "s" && _selCount == 0
		   && (_scLinkTargets.count > 0 || _scnActive == 1))
			return __scPickLinkTag();
		// M184i：`[record]` 是「快速存档」（官方会去写书签文件）。宿主自己的
		// 三槽存读档走 GalBoxVisual，这条路不需要真写文件；在单页自动推进
		// 里它必然因为存储路径而抛，直接消费。
		if((__gbK3Mask & 256) != 0 && nm == "record" && _selCount == 0) return void;
		// M184j：`[history]` / `[current]` 在 KAG3 里是「把这一句记进历史 /
		// 指定当前消息层」。宿主自己维护历史面板与自己的层号，这两个官方实现
		// 都要碰 MainWindow 的层表（这个包上没有 `handlers`，兼容表也没装上），
		// 交给它只会抛。KAGEX 的 `_selCount > 0` 分支照旧不动。
		if((__gbK3Mask & 512) != 0 && nm == "history" && _selCount == 0) return void;
		if((__gbK3Mask & 1024) != 0 && nm == "current" && _selCount == 0) return void;
		// M184k：`[nowait]` / `[endnowait]` 只是「这段别等点击」。宿主本来就
		// 每拍推进，等价于永久 nowait；官方实现要碰 conductor 的 wait 队列。
		if((__gbK3Mask & 2048) != 0 && nm == "nowait" && _selCount == 0) return void;
		if((__gbK3Mask & 4096) != 0 && nm == "endnowait" && _selCount == 0) return void;
		if((__gbK3Mask & 1) != 0 && nm == "wt") return void;
		// M184e：同上，`[trans]` 也只是「开始一个过渡」。宿主只收参数（
		// ScnEngine 自己会上报过渡），不做时间轴；交给官方 handler 会在
		// 单页模型里撞上 `comp` / 前后页那条链。这里消费掉。
		if((__gbK3Mask & 2) != 0 && nm == "trans")
		{
			// 参数照样上报给宿主（TRANS 用例要 transReports>=1，真机也要靠它
			// 知道「这里有个换场」），只是不把那套前后页/合成器链路跑起来。
			try
			{
				var tms = 0, tm = "", tok2 = args.split(" "), ti = 0;
				while(ti < tok2.count)
				{
					var tv = tok2[ti];
					if(tv.substring(0, 5) == "time=") tms = +tv.substring(5, tv.length - 5);
					else if(tv.substring(0, 7) == "method=") tm = tv.substring(7, tv.length - 7);
					ti++;
				}
				GalBoxVisual.setLayerTransition(-1, tms, tm);
			}
			catch(eTr) {}
			return void;
		}
		if((__gbK3Mask & 4) != 0 && nm == "stoptrans") return void;
		// M184f：单页模型没有背面页。`[backlay]`（把前台复制到背面）在这里
		// 无事可做；`[layopt page=back …]` 也一样 —— 官方 demo 就是
		// `backlay -> layopt page=back -> trans -> wt -> jump` 这一串，
		// 逐个把宿主卡死。前台的 layopt 照旧交出去，不动。
		if((__gbK3Mask & 8) != 0 && nm == "backlay") return void;
		if((__gbK3Mask & 16) != 0 && nm == "layopt" && args.indexOf("page=back") >= 0) return void;
		if(nm == "macro")
		{
			__scCaptureMacro(args);
			return void;
		}
		if(nm == "endmacro") return void;
		if(__macroDic[nm] !== void)
		{
			var ex = __scExpandMacro(nm, args);
			if(ex !== void) __scPushText(ex);
			return void;
		}
		return __scTag(nm, args);
	}
	// M2E63_END

	// M251：`[bg]` 从「只记账」改成**真出图**。
	//
	// 在此之前 __compatTagBg 只把 storage 记进 __galboxTags，一张图都不画：
	// 标题页的 `[title_bg file="title_bg.png" show]`（envinit.tjs 里的
	// event 类，展开成 bg 命令，storage 已被 _getImageName 解析成
	// image/sys/title_bg_cn.png）走到的就是这里，于是层建出来了、尺寸对，
	// 但 40 个有尺寸的层里**没有一个挂图**，picturedLayers=0。
	//
	// 真出图的做法沿用包内自己的 API：getLayerFromElm(elm) 拿到目标层，
	// 再 Layer.loadImages(storage) —— 和 KAGLayer 里 [image] 的落地路径一致。
	var __bgDrawn = 0;
	var __bgNoLayer = 0;
	var __bgErr = "";
	var __bgLast = "";

	function __compatTagBg(elm)
	{
		var st = (elm.storage === void) ? "" : elm.storage;
		try { kag.mainConductor.__bgStorage = st; } catch(e) {}
		try { global.__galboxTags["bg"] = st; } catch(e) {}
		try
		{
			if(st != "")
			{
				var ly = void;
				try { ly = this.owner.getLayerFromElm(elm); } catch(eL) { ly = void; }
				if(ly === void) { __bgNoLayer++; try { if(__bgNoLayer < 10) Debug.message("[bg] no-layer st="+st+" page="+(elm.page===void?"":""+elm.page)+" layer="+(elm.layer===void?"":""+elm.layer)); } catch(eD) {} }
				else
				{
					try { ly.loadImages(st); } catch(eI) { __bgErr = "" + eI.message; }
					try { if(__bgDrawn < 10) Debug.message("[bg] draw st="+st+" gid="+ly._gid+" w="+ly.width+" h="+ly.height+" err="+__bgErr); } catch(eD2) {}
					try { ly.visible = true; } catch(eV1) {}
					try { ly.opacity = 255; } catch(eV2) {}
					try { ly._syncVisual(); } catch(eS) {}
					__bgDrawn++;
					__bgLast = st;
				}
			}
		}
		catch(eB) { __bgErr = "" + eB.message; }
		return 0;
	}

	function __compatTagBgm(elm)
	{
		var st = (elm.storage === void) ? "" : elm.storage;
		try { global.__galboxTags["bgm"] = st; } catch(e) {}
		return 0;
	}

	function __compatTagSeq(elm, nm)
	{
		try
		{
			global.__galboxTags[nm] = (elm === void) ? 1 : 1;
		}
		catch(e) {}
		return 0;
	}

	function __compatTagSe(elm)
	{
		var st = (elm.storage === void) ? "" : elm.storage;
		try { global.__galboxTags["se"] = st; } catch(e) {}
		return 0;
	}

	// M4i：hook 名 → 兜底图。只在**知道该画什么**的几个名字上生效，
	// 不做前缀通配：通配会在别的页面上误触发（例如 game 页的 *.logo）。
	// M4i：把一张图真正推到 base 层。syshook 兜底与 clearlayers 兜底共用。
	function __applyFallback(st)
	{
		if(st == "") return 0;
		try
		{
			// 直接借 `bg` 标签的处理路径（它已经在 REALPLAY 上验证过能真解码
			// 并把 16x16 推上 base 层）。自己拼 getLayerFromElm + loadImages
			// 会撞 `Invalid argument`，因为那条路要的 elm 形态不一样。
			var e3 = %[];
			e3.page = "fore";
			e3.layer = "base";
			e3.storage = st;
			this.handlers["bg"](e3);
			__syshookFallbackHits++;
			__syshookFallbackLast = st;
			// M4l：真实标题页的视觉素材是 uipsd 里的 pimg（"PSB\0" 容器里一串
			// RIFF/WEBP 块）。有就叠在 base 层上 —— 宿主只搬字节，平台侧 ImageIO
			// 解 WebP；index=-1 表示「自动挑面积最大的块」，即标题背景板。
			if(__buildTitleUi() != 1)
			{
				__tryPimg(e3);
				__tryPimgLogo();
				__titleButton();
			}
			return 1;
		}
		catch(e6) { __syshookFallbackErr = "" + e6.message; return 0; }
	}

	// M4l：pimg 视觉。取不到层对象/取不到 gid 都只记原因，不抛。
	function __tryPimg(e3)
	{
		__pimgTried = 1;
		var pimg = "uipsd/cn/title_cn.pimg";
		try
		{
			if(!Storages.isExistentStorage(pimg)) { __pimgErr = "missing"; return 0; }
			var ly = this.owner.getLayerFromElm(e3);
			if(ly === void) { __pimgErr = "no-layer"; return 0; }
			var gid = ly._gid;
			if(gid === void || gid < 0) { __pimgErr = "no-gid"; return 0; }
			var r = GalBoxVisual.loadPimg(gid, pimg, -1);
			if(r != 1) { __pimgErr = "load-fail"; return 0; }
			__pimgOk = 1;
			return 1;
		}
		catch(e7) { __pimgErr = "" + e7.message; return 0; }
	}

	// M254：**用游戏自己的 UI 资源**搭标题页。
	//
	// uipsd/cn/title_cn.pimg 的 PSB 对象树里就写着每个元素的
	// 名字/左上/尺寸/可见/像素块号（48 层，@bg 1961x1198、@logo 33,60、
	// @newgame:defo 64,328 207x54 … @exit 65,966）。宿主侧 pimgUi 已把
	// 这份树解出来，这里只做两件事：按名字挑「默认状态」那一张，摆到原位。
	// 坐标、字号、素材全来自游戏资源，不自编。
	var _titleUiBuilt = 0;
	// M255：标题 UI 必须在游戏自己的 *title_start 整段走完之后再搭 ——
	// 我们原来挂在 syshook title.start（在 [clearlayers] **之前**），
	// 12 个按钮层刚挂上就被清掉，帧里只剩 0×0 的空壳。
	// 这里包一层游戏自己的 msgon/syspage：先让游戏跑完，再补我们的层。
	var __lateCtx = void;

	function __wrapLateTag(h, nm)
	{
		var orig = void;
		try { orig = h[nm]; } catch(e0) { orig = void; }
		if(orig === void) return 0;
		if(typeof orig != "Object") return 0;
		if(__compatInstalled2 === void) {}
		h[nm] = function(elm) {
			var r = 0;
			try { r = orig.call(this, elm); } catch(e1) {}
			try { __buildTitleUi(); } catch(e2) {}
			return r;
		};
		return 1;
	}
	var _titleUiErr = "";
	var _titleUiCount = 0;
	var _titleUiReload = -9;
	var __titleUiActed = "";
	var __titleUiActedTo = "";
	var __titleUiActErr = "";
	var __titleUiOn = 1;
	var _titleUiRects = %[];
	var _titleUiNames = %[];

	function __titleUiPick(nm)
	{
		if(nm == "@bg") return 1;
		if(nm == "@logo") return 1;
		if(nm == "@trial") return 1;
		if(nm.indexOf(":defo") > 0) return 1;
		return 0;
	}

	function __titleUiAdd(parent, base, e, nm, idx)
	{
		try
		{
			var ly = new Layer(parent.window, base);
			ly.name = nm;
			ly.setPos(e.l, e.t, e.w, e.h);
			ly.visible = true;
			ly.opacity = 255;
			var r = GalBoxVisual.loadPimg(ly._gid, "uipsd/cn/title_cn.pimg", e.b);
			if(r != 1) { _titleUiErr = "load:" + nm + "=" + r; }
			ly._syncVisual();
			try { Debug.message("[titleui] " + nm + " gid=" + ly._gid + " r=" + r + " vis=" + (ly.visible?1:0) + " op=" + ly.opacity + " w=" + ly.width + " h=" + ly.height); } catch(eD3) {}
			// ⚠️ 不能用 PSB 的层序号当下标：TJS2 数组**越界赋值会静默丢弃**，
			// 于是只有前 8 个（序号 0..7）进了表，@extra/@after/@bg 全丢，
			// 清屏后就再也补不回来。用连续自增下标。
			_titleUiRects[_titleUiCount] = %[n:nm, l:e.l, t:e.t, w:e.w, h:e.h, gid:ly._gid, b:e.b];
			_titleUiNames[nm] = ly;
			_titleUiCount++;
			return 1;
		}
		catch(e2) { _titleUiErr = "" + e2.message; return 0; }
	}

	// M256：游戏在 *title_wait 还会再跑一次 [syspage current]，它内部把
	// 前景层整片压成 visible=false / opacity=0 —— 我们刚挂上的 12 个按钮
	// 就全灭了。所以「已建过」不等于「还看得见」：每次都把存下来的层
	// 重新点亮一次（不新建层，避免越堆越多）。
	function __titleUiReshow()
	{
		if(__titleUiOn != 1) return 0;
		var i = 0;
		var n = _titleUiRects.count;
		var ok = 0;
		while(i < n)
		{
			var r = _titleUiRects[i];
			if(r !== void)
			{
				var ly = _titleUiNames[r.n];
				if(ly !== void)
				{
					try {
						ly.left = r.l; ly.top = r.t;
						ly.width = r.w; ly.height = r.h;
						ly.visible = true;
						ly.opacity = 255;
						// 先同步一次，让宿主侧把这一层重新登记出来（clear() 会把
						// VisualLayer 整条删掉，只留脚本对象，此时 loadPimg 会
						// 报 no-layer），再把同一个像素块挂回去。
						ly._syncVisual();
						var rr = 0;
						try { rr = GalBoxVisual.loadPimg(r.gid, "uipsd/cn/title_cn.pimg", r.b); } catch(eI2) { rr = -1; }
						_titleUiReload = rr;
						ly._syncVisual();
						ok++;
					} catch(eR) { _titleUiErr = "reshow:" + r.n + ":" + eR.message; }
				}
				else _titleUiErr = "reshow-nameless:" + r.n;
			}
			i = i + 1;
		}
		try { Debug.message("[titleui] reshow ok=" + ok + " reload=" + _titleUiReload + " err=" + _titleUiErr); } catch(eD4) {}
		return ok;
	}

	function __buildTitleUi()
	{
		if(_titleUiBuilt == 1) { __titleUiReshow(); return 1; }
		try
		{
			var ls = GalBoxVisual.pimgUi("uipsd/cn/title_cn.pimg");
			if(typeof ls != "Object") { _titleUiErr = "no-list:" + ("" + ls); return 0; }
			var n = ls.count;
			if(n === void || n <= 0) { _titleUiErr = "empty"; return 0; }
			var ow = (__lateCtx !== void) ? __lateCtx.owner : this.owner;
			var base = ow.fore.base;
			// PSB 的 layers[0] 是**最上面**那层（@trial），@bg 在 32 —— 也就是
			// 数组顺序是「从前到后」。宿主按建层先后决定叠放次序，所以要倒着建：
			// 先 @bg，最后 @trial/@logo，否则整张背景图会把菜单全盖住。
			// 同名层在 PSB 里出现两次：0~7 是「7 按钮版」（rm_clear），
			// 8~31 是「8 按钮版」（rm_noclear，多了 @extra/@after，行距 91）。
			// 两套同时画会叠在一起（实测「后日谈/系统设置」糊成一团）。
			// 规则：同名只保留**后出现**的那一个 —— 后出现的就是带完整状态组
			// 的那一套。
			var lastIdx = %[];
			var k = 0;
			while(k < n)
			{
				lastIdx["" + ls[k].n] = k;
				k = k + 1;
			}
			var i = n - 1;
			while(i >= 0)
			{
				var e = ls[i];
				var nm = "" + e.n;
				try { Debug.message("[tui] i=" + i + " nm=" + nm + " last=" + lastIdx[nm] + " v=" + e.v + " b=" + e.b + " pick=" + __titleUiPick(nm)); } catch(eT5) {}
				if(lastIdx[nm] == i && e.v == 1 && e.b >= 0 && __titleUiPick(nm) == 1)
					__titleUiAdd(ow.fore, base, e, nm, i);
				i = i - 1;
			}
			_titleUiBuilt = 1;
			try { Debug.message("[titleui] built=" + _titleUiCount + " err=" + _titleUiErr); } catch(eD) {}
			return 1;
		}
		catch(e1) { _titleUiErr = "" + e1.message; return 0; }
	}

	// M259：标题菜单的**触屏命中**。矩形就是 __titleUiAdd 摆的那一份，
	// 坐标空间与窗口一致（PSB 画布 1961x1198 按 1920x1080 直贴）。
	// 命中后把事件交回游戏自己的系统跳转表（addSysScript 注册的 to=xxx），
	// 不是我们自造的「下一步」。
	function __titleUiHit(x, y)
	{
		var i = 0;
		var n = _titleUiRects.count;
		while(i < n)
		{
			var r = _titleUiRects[i];
			if(r !== void && r.n != "@bg" && r.n != "@logo")
			{
				if(x >= r.l && x <= r.l + r.w && y >= r.t && y <= r.t + r.h)
					return r.n;
			}
			i = i + 1;
		}
		return "";
	}

	function __titleUiAction(nm)
	{
		if(nm == "@newgame:defo") return "game";
		if(nm == "@continue:defo") return "game";
		if(nm == "@dataload:defo") return "load";
		if(nm == "@flowchart:defo") return "cgmode";
		if(nm == "@extra:defo") return "exchview";
		if(nm == "@after:defo") return "after";
		if(nm == "@system:defo") return "option";
		if(nm == "@exit:defo") return "exit";
		return "";
	}

	function __titleUiHide()
	{
		__titleUiOn = 0;
		var i = 0;
		var n = _titleUiRects.count;
		while(i < n)
		{
			var r = _titleUiRects[i];
			if(r !== void)
			{
				var ly = _titleUiNames[r.n];
				if(ly !== void)
				{
					try { ly.visible = false; ly.opacity = 0; ly._syncVisual(); } catch(eH) {}
				}
			}
			i = i + 1;
		}
		return 1;
	}

	function __titleUiActivate(nm)
	{
		var to = __titleUiAction(nm);
		if(to == "") return 0;
		__titleUiActed = nm;
		__titleUiActedTo = to;
		if(to == "exit")
		{
			try { System.exit(); } catch(eX) { __titleUiActErr = "" + eX.message; }
			return 1;
		}
		// 「新游戏/继续」= 进正文：走我们 ScnEngine 的正门 `_scnBegin`，
		// 和 start.ks 里 `[sceneplay]/[exit storage=…]` 用的是同一条路
		//（不是自造的「下一句」）。进去之后把标题那 12 层收起来。
		if(to == "game")
		{
			var okg = 0;
			try { okg = _scnBegin("start.ks"); } catch(eG1) { __titleUiActErr = "scn:" + eG1.message; }
			if(okg != 1)
			{
				try { okg = _scnBegin(""); } catch(eG2) { __titleUiActErr = "scn2:" + eG2.message; }
			}
			if(okg == 1) { __titleUiHide(); return 1; }
			__titleUiActErr = "scn-fail:" + _scnPlayErr;
			return 0;
		}
		// 其它入口先走标签管线（后续接各自的系统脚本）
		// 走**标签管线**，不直接调 handler：直接把 `[sysjump to=…]` 注回
		// 剧本流，由真正的派发路径执行（上下文、open()、调用栈都与游戏
		// 自己写这一行时完全一致）。之前 `handlers["sysjump"].call(...)`
		// 虽然返回 ok=1，但 Conductor 已停，什么也没发生。
		try
		{
			__scPushText("[sysjump to=\"" + to + "\" from=\"title\"]");
			__titleUiOn = 0;
			return 1;
		}
		catch(e3) { __titleUiActErr = "push:" + e3.message; }
		return 0;
	}

	// M20：标题的「开始游戏」按钮。位置固定在窗口底部居中，尺寸固定，
	// 命中区由宿主在点击时按同一条矩形算 —— 两边用同一组常量，避免
	// 「画在这儿、点在那儿」。
	function __titleButton()
	{
		if(_titleBtnReady == 1) return 1;
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var tw = 220, th = 48;
			var bx = (bw - tw) / 2;
			// M23：两个按钮纵向排开（继续在下面），间距 12。
			var by = bh - th - 100;
			var bl = new Layer(this.owner, bg);
			_titleBtnLayer = bl;
			bl.setPos(bx, by, tw, th);
			bl.visible = true;
			bl.opacity = 255;
			// 6 = 竖向留白，让 24px 的字不贴顶。
			bl.drawText(0, 6, "开始游戏", 0xFFFFFF, 255, 0);
			bl._syncVisual();
			_titleBtnX = bx; _titleBtnY = by;
			_titleBtnW = tw; _titleBtnH = th;
			_titleBtnReady = 1;
			__titleButton2(bg, bw, bh, tw, th);
			return 1;
		}
		catch(eBtn) { _titleBtnErr = "" + eBtn.message; return 0; }
	}

	// M23「继续游戏」：没有存档就不画（玩家点了也没东西可读，比画一个死按钮好）。
	function __titleButton2(bg, bw, bh, tw, th)
	{
		if(_titleBtn2Ready == 1) return 1;
		try
		{
			var has = 0;
			try { has = GalBoxVisual.hasScnSave(); } catch(eH) { has = 0; }
			if(has != 1) return 0;
			var bx2 = (bw - tw) / 2;
			var by2 = bh - th - 40;
			var b2 = new Layer(this.owner, bg);
			_titleBtn2Layer = b2;
			b2.setPos(bx2, by2, tw, th);
			b2.visible = true;
			b2.opacity = 255;
			b2.drawText(0, 6, "继续游戏", 0xFFFFFF, 255, 0);
			b2._syncVisual();
			_titleBtn2Y = by2;
			_titleBtn2Ready = 1;
			return 1;
		}
		catch(eBtn2) { _titleBtnErr = "" + eBtn2.message; return 0; }
	}

	// 点「继续游戏」：读档 → 重新解析剧本 → 光标拨回存档点 → 继续分段播放。
	function _titleContinue()
	{
		if(_titleBtnPressed == 1) return 0;
		var rc = -1;
		try { rc = GalBoxVisual.loadScnProgress(); } catch(eC0) { rc = -1; }
		try { _titleContinueCalls = _titleContinueCalls + 1; } catch(eC1) {}
		// loadScnProgress 返回的是**光标位置**（不在 1/0 的语义里，<0 才是失败）。
		if(rc < 0) { _titleContinueErr = "load:" + rc; return 0; }
		_titleBtnPressed = 1;
		_scnActive = 1;
		// 读档后是一条**新的播放循环**：上一轮可能已经播到 _scnSegEnd=1，
		// 不清就永远不会再喂段（load 只重建了节点缓存与光标，不知道播放状态）。
		_scnSegEnd = 0;
		_scnSegErr = "";
		try { _restoreVisual(0); } catch(eC3) {}
		try { return _scnSegPlay(); }
		catch(eC2) { _titleContinueErr = "" + eC2.message; return 0; }
	}

	// M23：一次带坐标的点击。x/y 为窗口坐标；负坐标表示「按序号点」
	// （-1 = 继续、-2 = 开始），给测试和键盘走同一条语义。
	// M27：剧情里的「菜单」按钮 —— 右下角一个小方块。只在剧情进行中建，
	// 标题页不建（那里已经有开始/继续两个按钮）。
	function __menuButton()
	{
		if(_menuBtnReady == 1) return 1;
		if(_scnActive != 1) return 0;
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var bx = bw - _menuBtnW - 16;
			var by = bh - _menuBtnH - 16;
			var bl = new Layer(this.owner, bg);
			_menuBtnLayer = bl;
			bl.setPos(bx, by, _menuBtnW, _menuBtnH);
			// M264：`_syncVisual` 读的是后备成员 `_gbVisible/_gbOpacity`（不是
			// `visible/opacity` 属性）——只写属性的话这一层在快照里恒为
			// 「不可见、不透明度 0、无 ops」，玩家在正文里根本看不到按钮。
			// 三样一起写：后备成员给值、`_forceVis` 兜底、再同步一次。
			bl._gbVisible = 1;
			bl._gbOpacity = 255;
			bl._forceVis = 1;
			bl.visible = true;
			bl.opacity = 255;
			bl.drawText(8, 8, "菜单", 0xFFFFFF, 255, 0);
			bl.fillRect(0, 0, _menuBtnW, _menuBtnH, 0x1A1E2E, 200);
			bl._syncVisual();
			_menuBtnX = bx; _menuBtnY = by;
			_menuBtnReady = 1;
			return 1;
		}
		catch(eMb) { _menuErr = "btn:" + eMb.message; return 0; }
	}

	// 面板：三行「存档 / 读档 / 返回」。
	function _menuOpenPanel()
	{
		if(_chapOpen == 1) return 1;
		if(_menuOpen == 1) return 1;
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var px = (bw - _menuPanelW) / 2;
			var py = (bh - _menuPanelH) / 2;
			var pl = new Layer(this.owner, bg);
			_menuPanelLayer = pl;
			pl.setPos(px, py, _menuPanelW, _menuPanelH);
			pl.visible = true;
			pl.opacity = 235;
			// M40：快速存/读档（专用槽 9，不进三槽面板）—— 原版 F5/F9 的位置。
			pl._syncVisual();
			_menuPanelX = px; _menuPanelY = py;
			_menuOpen = 1;
			// M273：面板本体由宿主直画 —— 这里只把「要画什么」描述给它。
			// 格式：`@@ui:panel=宽x高;行高;标题;行1;行2;…`（空=收起）。
			try
			{
				var pd = "" + _menuPanelW + "x" + _menuPanelH + ";" + _menuItemH + ";6;" ;
				pd += ";存档;读档;历史;" + (_fastOn == 1 ? "快进：开" : "快进：关");
				pd += ";" + (_autoOn == 1 ? "自动：开" : "自动：关");
				pd += ";快速存档;快速读档;设置;章节回览;返回";
				GalBoxVisual.note("@@ui:panel=" + pd);
			}
			catch(eMo1) {}
			return 1;
		}
		catch(eMp) { _menuErr = "panel:" + eMp.message; return 0; }
	}

	function _menuClose()
	{
		_menuOpen = 0;
		try { GalBoxVisual.note("@@ui:panel=0"); } catch(eMc0) {}
		try { if(_menuPanelLayer !== null && _menuPanelLayer !== void) _menuPanelLayer.visible = false; }
		catch(eMc) {}
		return 1;
	}

	// 0=存档 1=读档 2=历史 3=快进（开关） 4=返回
	function _menuAct(i)
	{
		_menuLastAct = "" + i;
		if(i == 0) { _menuClose(); return _slotOpenPanel(0); }
		if(i == 1) { _menuClose(); return _slotOpenPanel(1); }
		if(i == 2)
		{
			_menuClose();
			return _histOpenPanel();
		}
		if(i == 3)
		{
			// M35：快进开关。宿主那侧只认 global.__galboxAutoAdvance，
			// 这里只是它的开关面板；关掉时一定要把 global 清回 0，
			// 否则玩家以为关了、剧情还在自己跑。
			_menuClose();
			if(_fastOn == 1)
			{
				_fastOn = 0;
				try { global.__galboxAutoAdvance = 0; } catch(eF0) {}
			}
			else
			{
				_fastOn = 1;
				try { global.__galboxAutoAdvance = 1; } catch(eF1) {}
			}
			return 1;
		}
		if(i == 5 || i == 6)
		{
			// M40：快速存/读档 —— 一键、专用槽 9、不弹面板。
			// 玩家在长剧情里想「先存一下再说」时，三步（菜单→存档→选槽）太慢。
			_menuClose();
			if(i == 5)
			{
				var qc = -1;
				try { qc = GalBoxVisual.saveScnProgress(9); } catch(eQ1) { _menuErr = "qsave:" + eQ1.message; }
				if(qc > 0) { _menuSaves = _menuSaves + 1; _quickSaves = _quickSaves + 1; _quickCursor = GalBoxVisual.scnSegCursor(); }
				return 1;
			}
			var qr = _applyLoad(9);
			if(qr >= 0)
			{
				_quickLoads = _quickLoads + 1;
				_quickCursor = qr;
			}
			return 1;
		}
		if(i == 7)
		{
			_menuClose();
			return _setOpenPanel();
		}
		// M49：章节回览。只列**读过**的章节 —— 和原版一样，没读到的
		// 不能跳，否则等于给玩家一个剧透用的传送门。
		if(i == 8)
		{
			_menuClose();
			return _chapOpenPanel();
		}
		if(i == 4)
		{
			// M38：自动。和快进互斥 —— 两个都开等于快进，玩家会以为自动坏了。
			_menuClose();
			if(_autoOn == 1) { _autoOn = 0; }
			else
			{
				_fastOn = 0;
				try { global.__galboxAutoAdvance = 0; } catch(eA0) {}
				_autoOn = 1;
				_autoLastMs = 0;   // 立刻允许走第一句
			}
			return 1;
		}
		_menuClose();
		return 1;
	}

	// M39：设置面板。原版能调「自动速度」和「字号」—— 100 小时的对白，
	// 1.2 秒一句有人嫌快、2.5 秒一句有人嫌慢，字号更是老花眼的第一需求。
	function _gapText()
	{
		if(_setGapIdx == 0) return "1.0 秒";
		if(_setGapIdx == 2) return "2.5 秒";
		return "1.5 秒";
	}

	function _setRender()
	{
		try
		{
			var l = _setLayer;
			if(l === void || l === null) return 0;
			try { l.clearOps(); } catch(eSC) {}
			var r0 = "自动间隔：" + _gapText();
			var r1 = "字号：" + _fontSize;
			var r2 = "返回";
			l._syncVisual();
			// M281：设置面板此前只走骨架层 drawText —— 帧快照里恒空，
			// 玩家点「设置」等于点了块玻璃，剧情还在背后往前跑。改宿主直画
			// （和菜单/存档槽/历史同一条 @@ui:panel 通道）。
			try
			{
				GalBoxVisual.note("@@ui:panel=" + _setW + "x" + _setH + ";" + _setRowH + ";44;设置;"
					+ r0 + ";" + r1 + ";" + r2);
			}
			catch(eSd2) {}
			_setOpen = 1;
			return 1;
		}
		catch(eSR) { _menuErr = "setrender:" + eSR.message; return 0; }
	}

	function _setOpenPanel()
	{
		if(_setOpen == 1) return _setRender();
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var l = new Layer(this.owner, bg);
			_setLayer = l;
			_setX = (bw - _setW) / 2;
			_setY = (bh - _setH) / 2;
			l.setPos(_setX, _setY, _setW, _setH);
			l.visible = true;
			l.opacity = 240;
			_setOpen = 1;
			return _setRender();
		}
		catch(eSO) { _menuErr = "setopen:" + eSO.message; return 0; }
	}

	function _setClose()
	{
		_setOpen = 0;
		try { GalBoxVisual.note("@@ui:panel=0"); } catch(eSc1) {}
		try { if(_setLayer !== null && _setLayer !== void) _setLayer.visible = false; }
		catch(eSCl) {}
		return 1;
	}

	// 点设置里的三行：0=切自动间隔（1.0 / 1.5 / 2.5 秒三档循环）
	// 1=切字号（22 / 24 / 28）2=返回
	function _setAct(i)
	{
		if(i == 0)
		{
			_setGapIdx = _setGapIdx + 1;
			if(_setGapIdx > 2) _setGapIdx = 0;
			if(_setGapIdx == 0) _autoGap = 1000;
			else if(_setGapIdx == 2) _autoGap = 2500;
			else _autoGap = 1500;
			return _setRender();
		}
		if(i == 1)
		{
			if(_fontSize == 22) _fontSize = 24;
			else if(_fontSize == 24) _fontSize = 28;
			else _fontSize = 22;
			// 直接改 KAG 消息层的字号 —— 下一次 drawText 就按新字号重新排版。
			// 类方法里 `global.kag` 读不到（M27 的坑），走自己的 owner。
			try { this.owner.fore.messages[0].fontSize = _fontSize; } catch(eSF) {}
			return _setRender();
		}
		return _setClose();
	}

	// M30：回想。数据源是**玩家真读过的字**（宿主 drawText 逐字攒的行），
	// 不是剧本原文 —— 跳过、快进、选项分叉看到的都一致。
	function _histOpenPanel()
	{
		// M36：已经开着就当成「回到最新一页」并重画，不再建第二个层。
		if(_histOpen == 1) { _histScroll = 0; return _histRender(); }
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var total = GalBoxVisual.textLineCount();
			_histLines = total;
			_histScroll = 0;
			_histDump = "";
			var l = new Layer(this.owner, bg);
			_histLayer = l;
			_histX = (bw - _histW) / 2;
			_histY = (bh - _histH) / 2;
			l.setPos(_histX, _histY, _histW, _histH);
			l.visible = true;
			l.opacity = 240;
			_histOpen = 1;
			return _histRender();
		}
		catch(eHp) { _menuErr = "hist:" + eHp.message; return 0; }
	}

	// M36：把「画哪 12 行」抽出来 —— 翻页时重画同一层，而不是再建一个。
	// 45 188 句的剧本，只能看最近 12 行等于没有历史。
	function _histRender()
	{
		try
		{
			var l = _histLayer;
			if(l === void || l === null) return 0;
			try { l.clearOps(); } catch(eC) {}
			var total = 0;
			try { total = GalBoxVisual.textLineCount(); } catch(eT) { total = 0; }
			var rows = 12;
			var start = total - rows - _histScroll * rows;
			if(start < 0) start = 0;
			if(start > total) start = 0;
			var hdesc = "";
			_histDump = "";
			var shown = 0;
			var r = 0;
			while(r < rows)
			{
				var idx = start + r;
				if(idx >= total) break;
				var txt = "" + GalBoxVisual.textLine(idx);
				// 一行放不下就截断：面板宽度是固定的，溢出会压在边框外。
				if(txt.length > 34) txt = txt.substring(0, 34);
				if(txt != "") hdesc = hdesc + ";" + txt;
				if(shown < 8) _histDump = _histDump + txt + "|";
				shown = shown + 1;
				r = r + 1;
			}
			_histShown = shown;
			_histStart = start;
			_histFirst = (shown > 0) ? ("" + GalBoxVisual.textLine(start)) : "";
			l._syncVisual();
			// M274：历史面板同样交给宿主直画。
			try
			{
				GalBoxVisual.note("@@ui:panel=" + _histW + "x" + _histH + ";" + _histRowH + ";40;历史 "
					+ (start + 1) + "-" + (start + shown) + " / " + total + hdesc);
			}
			catch(eHd) {}
			return 1;
		}
		catch(eHR) { _menuErr = "histrender:" + eHR.message; return 0; }
	}

	// dir=1 往更早翻（上），dir=-1 往更新翻（下）。到边界就停在边界。
	// M45：点历史里的某一行 = 回到那一句。原来只能看不能点，玩家想重读
	// 一段得自己从头再点几十下 —— 面板摆在那儿却没用。
	function _histAct(row)
	{
		if(row < 0 || row >= _histShown) return 0;
		var n = -1;
		try { n = GalBoxVisual.textLineNode(_histStart + row); } catch(eHJ) { n = -1; }
		if(n < 0) return 0;
		var rc = -1;
		try { rc = GalBoxVisual.seekScnCursor(n); } catch(eHJ2) { rc = -1; }
		if(rc < 0) return 0;
		_histJumps = _histJumps + 1;
		_histJumpNode = n;
		_histClose();
		// 跳完要重新喂一段，否则画面停在**跳之前**那句上，
		// 玩家会以为点击没生效。
		_scnSegEnd = 0;
		_scnSegErr = "";
		try { _scnSegPlay(); } catch(eHJ3) { _scnSegErr = "histjump:" + eHJ3.message; }
		return 1;
	}

	function _histScrollBy(dir)
	{
		if(_histOpen != 1) return 0;
		try
		{
			var total = 0;
			try { total = GalBoxVisual.textLineCount(); } catch(eT2) { total = 0; }
			var rows = 12;
			// ⚠️ TJS2 的 `/` 出浮点，`(x) | 0` 会在 double 上抛；整数除必须写 `\`。
			var maxPage = 0;
			if(total > rows) maxPage = (total - 1) \ rows;
			_histScroll = _histScroll + dir;
			if(_histScroll < 0) _histScroll = 0;
			if(_histScroll > maxPage) _histScroll = maxPage;
			return _histRender();
		}
		catch(eSB) { _menuErr = "hists:" + eSB.message; return 0; }
	}

	function _histClose()
	{
		_histOpen = 0;
		try { GalBoxVisual.note("@@ui:panel=0"); } catch(eHc0) {}
		try { if(_histLayer !== null && _histLayer !== void) _histLayer.visible = false; }
		catch(eHc) {}
		return 1;
	}

	// M31：三个存档槽。标题页从 M25 起就有 3 槽，剧情菜单到这一轮才跟上。
	function _slotOpenPanel(mode)
	{
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			_slotMode = mode;
			_slotMarks = "";
			_slotStamps = "";
			_slotLineMask = "";
			var l = new Layer(this.owner, bg);
			_slotLayer = l;
			_slotX = (bw - _slotW) / 2;
			_slotY = (bh - _slotH) / 2;
			l.setPos(_slotX, _slotY, _slotW, _slotH);
			l.visible = true;
			l.opacity = 240;
			var i = 0;
			var desc = "";
			while(i < 3)
			{
				var has = 0;
				try { has = GalBoxVisual.hasScnSave(i); } catch(eHs) { has = 0; }
				_slotMarks = _slotMarks + ((has == 1) ? "1" : "0");
				// M37：光写「（已存档）」玩家分不清三个槽谁是谁 —— 带上时间和那一句。
				var label = "槽 " + (i + 1);
				var stp = "", lne = "";
				if(has == 1)
				{
					try { stp = "" + GalBoxVisual.scnSlotStamp(i); } catch(eS1) { stp = ""; }
					try { lne = "" + GalBoxVisual.scnSlotLabel(i); } catch(eS2) { lne = ""; }
					if(stp != "") label = label + "  " + stp;
					else label = label + "（已存档）";
					// ⚠️ 空串在 TJS2 里是空指针字符串，先判 != "" 再谈 .length。
					if(lne != "")
					{
						if(lne.length > 14) lne = lne.substring(0, 14) + "…";
						label = label + "  " + lne;
					}
				}
				// 诊断用：时间戳（只含数字与 -: 空格，塞进 |slot= 不会串味）+
				// 「这一槽有没有摘要」的位掩码。摘要本身有逗号/竖线，别进诊断串。
				if(stp != "")
				{
					if(_slotStamps != "") _slotStamps = _slotStamps + ";";
					_slotStamps = _slotStamps + stp;
				}
				_slotLineMask = _slotLineMask + ((lne != "") ? "1" : "0");
				if(has != 1) label = label + "（空）";
				// 空槽也画出来，玩家点一片空白会以为是卡住了。
				desc = desc + ";" + label;
				i = i + 1;
			}
			l._syncVisual();
			// M274：槽面板同样由宿主直画（骨架层的 drawText 不落快照）。
			try
			{
				GalBoxVisual.note("@@ui:panel=" + _slotW + "x" + _slotH + ";" + _slotRowH + ";44;"
					+ ((mode == 0) ? "存档到哪个槽" : "从哪个槽读取") + desc);
			}
			catch(eSd) {}
			_slotOpen = 1;
			return 1;
		}
		catch(eSp) { _menuErr = "slot:" + eSp.message; return 0; }
	}

	function _slotClose()
	{
		_slotOpen = 0;
		try { GalBoxVisual.note("@@ui:panel=0"); } catch(eSc0) {}
		try { if(_slotLayer !== null && _slotLayer !== void) _slotLayer.visible = false; }
		catch(eSc) {}
		return 1;
	}

	// M42：读档只恢复游标，画面得等下一句 [bg] 才回来 —— 中间是一块黑。
	// 这里把「最近一次真正画上去的背景」重新走一遍官方 bg handler：
	// 参数、层名、缩放全部一致，不是另写一套画法。
	// M47：给一张立绘挑层。同角色复用原层（换表情），新角色占空层
	// （同屏多人），三层都占满就覆盖最早的。
	// M47：合成判据。伪 elm 只带 storage（+dress/face），走的是真 handler。
	function _fgSynth(kind)
	{
		var st = "";
		if(kind == 0) st = "fgimage/合成甲/a";
		else if(kind == 1) st = "fgimage/合成甲/b";   // 同一角色换表情
		else if(kind == 2) st = "fgimage/合成乙/a";   // 第三个角色
		var elm = %[];
		elm.storage = st;
		elm.page = "fore";
		elm.layer = "fg";
		// 合成 elm 是判据用的假人，不能污染「存档要恢复哪张立绘」那条记录：
		// 真 handler 会 noteFgShown，这里前后各存一次再写回去。
		var oSt = "", oD = "", oF = "";
		try { oSt = this._lastFgShown; oD = this._lastFgDress; oF = this._lastFgFace; } catch(eSn0) {}
		try { this.handlers["fg"](elm); } catch(eSyn) { return 0; }
		try { this._lastFgShown = oSt; this._lastFgDress = oD; this._lastFgFace = oF; } catch(eSn1) {}
		try { GalBoxVisual.noteFgShown(oSt, oD, oF, -1); } catch(eSn2) {}
		return 1;
	}

	function _pickFgSlot(key)
	{
		if(_fgKeys === void) _fgKeys = ["", "", ""];
		var i = 0;
		while(i < 3)
		{
			if(_fgKeys[i] == key && key != "") return i;
			i = i + 1;
		}
		i = 0;
		while(i < 3)
		{
			if(_fgKeys[i] == "") { _fgKeys[i] = key; return i; }
			i = i + 1;
		}
		_fgKeys[0] = key;
		return 0;
	}

	// M48：读档前把三层立绘全部撤掉。不清的话「存档时只有一个人」的档
	// 读回来，屏幕上还留着后来进来的那个 —— 场景切了，人没走。
	// M293：章节回览重做。旧版列的是 KAG 内部的 chunk 标签
	// （`com_part_1:2`、`dummy1`），玩家看到的就是 `com_part_2:2` 这种鬼名字；
	// 而且这一版面板一个字都没画（没有 @@ui:panel），只有一块空板。
	// 现在列 scenelist 里的**真章节**，名字取 scenelist 的 title。
	function _chapTitleOf(e)
	{
		var ti = "";
		try { if(e.title !== void) ti = "" + e.title; } catch(eT0) { ti = ""; }
		if(ti == "")
		{
			var st0 = "";
			try { if(e.storage !== void) st0 = "" + e.storage; } catch(eT1) { st0 = ""; }
			// TJS2 的 String 没有 lastIndexOf —— 用 split 取最后一段。
			var seg = st0.split("/");
			if(seg.count > 0) st0 = seg[seg.count - 1];
			// 只砍 .ks / .scn 后缀 —— 版本号（ver1.07）是玩家用来认章的，别砍掉。
			if(st0.length > 3 && st0.substring(st0.length - 3, 3) == ".ks")
				st0 = st0.substring(0, st0.length - 3);
			else if(st0.length > 4 && st0.substring(st0.length - 4, 4) == ".scn")
				st0 = st0.substring(0, st0.length - 4);
			ti = st0;
		}
		return ti;
	}

	function _chapOpenPanel()
	{
		if(_chapOpen == 1) return 1;
		try
		{
			// M295：没有 scenelist 的包（切片 / 用户拖进来的目录包很常见）不该
			// 一开面板就说 "chap:no list"。退回**枚举归档里真实存在的 scn/*.scn**
			// —— 与「只列包里真有的章」同一条原则，只是数据源从索引换成目录本身。
			var __noList = 0;
			if(_scnFlowLoad() != 1) { __noList = 1; }
			// scenelist 是「一个一个场景块」（已实测 869 条），不是章节 ——
			// 直接列会把 869 个 `chapter 1-1` 全摊出来。章节按**剧本文件**归并：
			// 一本 .scn = 一章，名字取文件名。
			_chapStor = [];
			_chapName = [];
			if(__noList == 1)
			{
				try
				{
					var _fl = GalBoxVisual.scnFiles();
					var _fi = 0;
					while(_fi < _fl.count)
					{
						var _fe = _fl[_fi];
						var _fs = (_fe.storage === void) ? "" : "" + _fe.storage;
						if(_fs != "")
						{
							_chapStor.push(_fs);
							var _ft = (_fe.title === void) ? "" : "" + _fe.title;
							_chapName.push(_ft);
						}
						_fi = _fi + 1;
					}
				}
				catch(eNL) { _menuErr = "chap:no list:" + eNL.message; return 0; }
			}
			var i = 0;
			while(__noList == 0 && i < _flowList.count)
			{
				var e = _flowList[i];
				var st = (e.storage === void) ? "" : "" + e.storage;
				if(st != "")
				{
					var dup = 0;
					var j = 0;
					while(j < _chapStor.count)
					{
						if(_chapStor[j] == st) { dup = 1; break; }
						j = j + 1;
					}
					if(dup == 0)
					{
						var nm = _chapTitleOf(e);
						if(nm == "") nm = "第 " + (_chapStor.count + 1) + " 章";
						_chapStor.push(st);
						_chapName.push(nm);
					}
				}
				i = i + 1;
			}
			// **只列包里真有的章**。切片只带 001–003 三本时，scenelist 里另外
			// 89 本根本不存在 —— 列出来就是「一屏打不开的章」，复习方点哪个都
			// 没反应。`_scnResolve` 为空的直接剔掉，章号按剩下的一本本编。
			var kp2 = 0;
			var fs2 = [];
			var fn2 = [];
			while(kp2 < _chapStor.count)
			{
				var sst2 = _chapStor[kp2];
				var have2 = 0;
				if(_scnResolve(sst2) != "") have2 = 1;
				else if(_chapKey(sst2) == _chapKey(_scnPlayStorage)) have2 = 1;
				if(have2 == 1) { fs2.push(sst2); fn2.push(_chapName[kp2]); }
				kp2 = kp2 + 1;
			}
			_chapStor = fs2;
			_chapName = fn2;
			var n = _chapStor.count;
			_chapCount = n;
			if(n <= 0) { _menuErr = "chap:no entries"; return 0; }
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			// 板子高度跟着章数走：标题 + n 章 + 「× 关闭」。固定 408 在只剩
			// 3 章的切片上会留一大片空白，看着像「没画完」。
			_chapH = _chapTop + _chapRowH * (n + 1) + 16;
			_chapX = (bw - _chapW) / 2;
			_chapY = (bh - _chapH) / 2;
			var cur = -1;
			var k = 0;
			// 正在播的那一本以 `_scnPlayStorage` 为准（_scnBegin 里落的值，
			// 带 .scn 后缀、和 scenelist 里的写法一致）；没有就退回 flow 游标。
			var keyCur = _chapKey(_scnPlayStorage != "" ? _scnPlayStorage : _flowCurStorage);
			while(k < n)
			{
				if(_chapKey(_chapStor[k]) == keyCur) { cur = k; break; }
				k = k + 1;
			}
			var desc = "";
			var m = 0;
			while(m < n && m < 9)
			{
				var nm2 = _chapName[m];
				if(nm2.length > 30) nm2 = nm2.substring(0, 30) + "…";
				if(m == cur) nm2 = "▶ " + nm2;
				else nm2 = ((cur >= 0 && m < cur) ? "● " : "○ ") + nm2;
				desc = desc + ";" + nm2;
				m = m + 1;
			}
			desc = desc + ";× 关闭";
			_chapCur = cur;
			_chapDbg = "play=" + _scnPlayStorage + "|s0=" + _chapStor[0] + "|flow=" + _flowCurStorage;
			_chapOpen = 1;
			// 行几何与命中矩形共用同一组数：正文首行 y=12、行高 32。
			// 标题固定在 y=8（宿主画 30 号字），正文首行必须让开标题 —— 上一版
			// 首行 y=12 与标题重叠，面板上「章节回览」和第一章糊在一起。
			try { GalBoxVisual.note("@@ui:panel=" + _chapW + "x" + _chapH + ";" + _chapRowH + ";" + _chapTop + ";章节回览" + desc); }
			catch(eCn) { _menuErr = "cn:" + eCn.message; }
			return 1;
		}
		catch(eCP) { _menuErr = "chap:" + eCP.message; return 0; }
	}

	function _chapClose()
	{
		_chapOpen = 0;
		try { GalBoxVisual.note("@@ui:panel=0"); } catch(eCc0) {}
		try { if(_chapLayer !== null && _chapLayer !== void) _chapLayer.visible = false; }
		catch(eCC) {}
		return 1;
	}

	// 点第 i 章：跳到那本剧本的开头（一本 .scn = 一章）。
	function _chapAct(i)
	{
		if(i < 0) return _chapClose();
		if(_chapStor === void || i >= _chapStor.count) return _chapClose();
		var st = _chapStor[i];
		if(st == "") return _chapClose();
		// 原版语义：**没读过的章不能跳**（否则回览就是个剧透传送门）。
		var seen = 0;
		try { seen = GalBoxVisual.scnStorageRead(_chapKey(st)); } catch(eCSeen) { seen = 0; }
		if(_chapKey(st) == _chapKey(_scnPlayStorage)) seen = 1;   // 正在播的这一章当然算读过
		if(seen != 1) { _menuErr = "chap:unread"; return _chapClose(); }
		_chapLast = i;
		_chapActs = _chapActs + 1;
		var same = (st == _scnPlayStorage) ? 1 : 0;
		_chapClose();
		_chapNode = 0;
		if(same == 1 && _scnActive == 1)
		{
			// 同一本：游标拨回开头，接着分段播。
			try { GalBoxVisual.seekScnCursor(0); } catch(eCA0) { _scnSegErr = "chap:" + eCA0.message; }
			_scnSegEnd = 0;
			try { _scnSegPlay(); } catch(eCA1) { _scnSegErr = "chap:" + eCA1.message; }
			return 1;
		}
		// 换本：把 scenelist 游标对齐到这一本的第一条，之后播完才接得上下章。
		try { _scnFlowSeek(st); } catch(eCA2) {}
		if(_scnBegin(st) == 1) return 1;
		return 0;
	}

	function _fgClear()
	{
		try { if(_fgLayer !== void) _fgLayer.forceVisible(0); } catch(eC0) {}
		try { if(_fgLayer2 !== void) _fgLayer2.forceVisible(0); } catch(eC1) {}
		try { if(_fgLayer3 !== void) _fgLayer3.forceVisible(0); } catch(eC2) {}
		_fgKeys = ["", "", ""];
		try { GalBoxVisual.noteFgShown("", "", "", -1); } catch(eC3) {}
		try { GalBoxVisual.noteFgShown("", "", "", 0); } catch(eC4) {}
		try { GalBoxVisual.noteFgShown("", "", "", 1); } catch(eC5) {}
		try { GalBoxVisual.noteFgShown("", "", "", 2); } catch(eC6) {}
	}

	// M293：**读档只有一条路**。面板读档、快速读档此前各写一份，快速读档那份
	// 漏掉了「换成本 + 拨回游标 + 补画存档那句」，于是读回来文字还接着原剧本。
	function _applyLoad(i)
	{
		var rc = -1;
		try { rc = GalBoxVisual.loadScnProgress(i); } catch(eLd) { _menuErr = "load:" + eLd.message; }
		if(rc < 0) return -1;
		_menuLoads = _menuLoads + 1;
		_menuLoadCursor = rc;
		_menuSlot = i;
		_scnSegEnd = 0;
		_scnSegErr = "";
		var sst = "";
		try { sst = "" + GalBoxVisual.scnLoadedStorage(); } catch(eLs) { sst = ""; }
		if(sst != "")
		{
			try { _scnFlowSeek(sst); } catch(eFs) {}
			var keepsame = _scnPlayStorage;
			_scnPlayStorage = "";
			_scnSameBegins = 0;
			var okb = 0;
			try { okb = _scnBegin(sst); } catch(eSb) { _scnSegErr = "slotbegin:" + eSb.message; }
			if(okb != 1) _scnPlayStorage = keepsame;
			// `_scnBegin` 里的 loadScnScript 从 0 开始，这里把游标拨回存档位。
			try { rc = GalBoxVisual.loadScnProgress(i); } catch(eLs2) {}
		}
		// 先恢复背景/立绘（bg handler 会清文字层），再把存档那句补回屏幕。
		try { _restoreVisual(i); } catch(eRs1) {}
		try { GalBoxVisual.scnRestoreLine(); } catch(eRl) {}
		// 换本成功就不要再喂一段：游标停在「下一句」，再喂一段等于把屏幕推进
		// 到下一句，玩家看到的就是「读档落点偏了一句」。
		if(sst == "")
		{
			try { _scnSegPlay(); } catch(eSp2) { _scnSegErr = "slot:" + eSp2.message; }
		}
		return rc;
	}

	function _restoreVisual(slot)
	{
		try { this._fgClear(); } catch(eRC) {}
		// 恢复的是「存档那一刻」的背景，不是「现在屏幕上」的 —— 读档前屏幕
		// 往往已经往前走了一段，用 _lastBgShown 会把错误的画面画回去。
		var st = "";
		try { st = "" + GalBoxVisual.restoreBgName(slot); } catch(eR0) { st = ""; }
		// M48：早退只能跳过「背景这一件事」。以前 bg 相同就直接 return 0，
		// 结果同一张背景下存的档读回来，BGM 和立绘全都不恢复。
		var _bgSame = 0;
		if(st != "" && _restoreBgAppl >= 1 && _restoreBgStorage == st) _bgSame = 1;
		if(st != "" && _bgSame == 0)
		{
			var e3 = %[];
			e3.page = "fore";
			e3.layer = "base";
			e3.storage = st;
			e3.time = 0;
			try { this.handlers["bg"](e3); }
			catch(eR1) { _restoreErr = "" + eR1.message; }
			_restoreBgStorage = st;
			_restoreBgAppl = _restoreBgAppl + 1;
		}
		// M43：BGM 一起接回来。存档时录的是「那一刻在放的那首」，
		// 空串 = 存档时本来就没在放，那就保持安静。
		var bg = "";
		try { bg = "" + GalBoxVisual.restoreBgmName(slot); } catch(eR2) { bg = ""; }
		if(bg != "")
		{
			try
			{
				GalBoxSound.play(bg, -1, 1);
				_restoreBgmAppl = _restoreBgmAppl + 1;
				_restoreBgmStorage = bg;
			}
			catch(eR3) { _restoreErr = "bgm:" + eR3.message; }
		}
		// M44：立绘。meta 里存的是 "storage|dress|face"，宿主原样给回来，
		// TJS2 没有 split，这里用宿主的三个出口分开取。
		// M48：**整屏**恢复 —— meta 存了三层各站着谁，逐个摆回去。
		// 顺序很重要：先摆 slot 0 的人，_pickFgSlot 会按原顺序重新分到 0/1/2。
		var fi = 0;
		while(fi < 3)
		{
			var fg = "";
			try { fg = "" + GalBoxVisual.restoreFgStorage(slot, fi); } catch(eR4) { fg = ""; }
			if(fg != "")
			{
				var fe = %[];
				fe.page = "fore";
				fe.layer = "fg";
				fe.storage = fg;
				fe.dress = "";
				fe.face = "";
				try { fe.dress = "" + GalBoxVisual.restoreFgDress(slot, fi); } catch(eR5) {}
				try { fe.face = "" + GalBoxVisual.restoreFgFace(slot, fi); } catch(eR6) {}
				try
				{
					this.handlers["fg"](fe);
					_restoreFgAppl = _restoreFgAppl + 1;
					_restoreFgStorage = fg;
				}
				catch(eR7) { _restoreErr = "fg:" + eR7.message; }
			}
			fi = fi + 1;
		}
		return 1;
	}

	function _slotAct(i)
	{
		if(_slotMode == 0)
		{
			var rc = -1;
			try { rc = GalBoxVisual.saveScnProgress(i); } catch(eSs) { _menuErr = "save:" + eSs.message; }
			if(rc > 0)
			{
				_menuSaves = _menuSaves + 1;
				_menuSaveCursor = GalBoxVisual.scnSegCursor();
				_menuSlot = i;
			}
			_slotClose();
			return 1;
		}
		var rc2 = _applyLoad(i);
		_slotClose();
		return 1;
	}

	// _tapAt 只写「点了哪个」，真动作在点击 snippet 里做（和标题按钮同一条路）。
	function _menuTap(tag)
	{
		if(tag == "slotcancel") { _slotClose(); return 1; }
		if(tag.length > 4 && tag.substring(0, 4) == "slot") return _slotAct(+tag.substring(4, tag.length - 4));
		if(tag == "histopen") return _histOpenPanel();
		if(tag == "histclose") return _histClose();
		if(tag == "histup") return _histScrollBy(1);
		if(tag == "histdown") return _histScrollBy(-1);
		// M45：hist0..hist11 = 点历史面板的某一行。
		// ⚠️ 必须排在 exact 匹配（histopen/histclose/histup/histdown）**之后**，
		// 否则 "histdown" 会被当成第 0 行点掉（substring 出来不是数字 → 0）。
		if(tag.length > 4 && tag.substring(0, 4) == "hist")
		{
			var hn = +tag.substring(4, tag.length - 4);
			if(hn >= 0 && hn < 12) return _histAct(hn);
		}
		// M49：chap0..chap8 = 点章节回览面板的第 i 行。
		if(tag.length > 4 && tag.substring(0, 4) == "chap")
		{
			var cn = +tag.substring(4, tag.length - 4);
			return _chapAct(cn);
		}
		// M47：fgsyn0/1/2 = 合成「第二人 / 第二人换表情 / 第三人」。
		if(tag.length >= 5 && tag.substring(0, 5) == "fgsyn")
			return _fgSynth(+tag.substring(5, tag.length - 5));
		if(tag.length > 3 && tag.substring(0, 3) == "set") return _setAct(+tag.substring(3, tag.length - 3));
		// M41：测试用 —— 把整本标成已读（模拟二周目）。不弹面板、不动游标。
		if(tag == "mnuall")
		{
			try { GalBoxVisual.markVisitedTo(1000000); } catch(eAll) {}
			// M295：「已读」现在有两层 —— 节点级（gScnVisited，供快进）和章节级
			// （__scn_visited_<hash>.txt，供「未读章不可跳」）。只标节点级的话，
			// 面板上每一章仍是「未读」，点下去照样被拦。
			try
			{
				if(_chapStor !== void)
				{
					var _ai = 0;
					while(_ai < _chapStor.count)
					{
						GalBoxVisual.markStorageRead(_chapKey(_chapStor[_ai]));
						_ai = _ai + 1;
					}
				}
			}
			catch(eAll2) {}
			return 1;
		}
		if(tag == "mnufile") { try { GalBoxVisual.visitedFileText(); } catch(eVF) {} return 1; }
		// M295：清零要把**章节级「读过」**也清掉（clearStorageRead）。只清节点级
		// （clearVisited）的话，「未读章不可跳」的判据在同一个存档目录里跑第二次
		// 就会因为上一轮留下的 __scn_visited_*.txt 而失效。
		if(tag == "mnuclear")
		{
			try { GalBoxVisual.clearVisited(); } catch(eCV) {}
			try { GalBoxVisual.clearStorageRead(); } catch(eCV2) {}
			return 1;
		}
		if(tag == "mnubtn") { if(_menuOpen == 1) return _menuClose(); return _menuOpenPanel(); }
		var s = tag.substring(3, tag.length - 3);
		if(s == "") return 0;
		return _menuAct(+s);
	}

	// M26：把选项画成一条竖排层（每个选项一条 drawText，命中区按同一组
	// 常量算）。布局常量两边共用，避免「画在这儿、点在那儿」。
	function _selectBuild(n)
	{
		try
		{
			var bg = this.owner.fore.base;
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			var tw = 420, th = 52, gap = 10;
			var totalH = n * th + (n - 1) * gap;
			var top = (bh - totalH) / 2;
			var bx = (bw - tw) / 2;
			var bl = new Layer(this.owner, bg);
			_selLayer = bl;
			bl.setPos(bx, top, tw, totalH);
			bl.visible = true;
			bl.opacity = 255;
			var i = 0;
			while(i < n)
			{
				bl.drawText(0, i * (th + gap) + 14, _selTexts[i], 0xFFFFFF, 255, 0);
				i = i + 1;
			}
			bl._syncVisual();
			_selX = bx; _selY = top; _selW = tw; _selH = th; _selGap = gap;
			return 1;
		}
		catch(eB) { _selErr = "build:" + eB.message; return 0; }
	}

	// M26：选中某个选项 -> 宿主把游标拨到目标标签，接着分段播。
	function _selectPick(i)
	{
		if(_selActive != 1) return 0;
		if(i < 0 || i >= _selCount) return 0;
		var tg = "" + _selTargets[i];
		_selLastPick = tg;
		_selActive = 0;
		_selPicks = _selPicks + 1;
		try
		{
			if(_selLayer !== null && _selLayer !== void) _selLayer.visible = false;
		}
		catch(eH) {}
		try { _selChooseRet = GalBoxVisual.scnChoose(tg); }
		catch(eC) { _selErr = "choose:" + eC.message; _selChooseRet = -1; }
		if(_selChooseRet >= 0)
		{
			_scnSegEnd = 0;
			_scnSegErr = "";
			try { _scnSegPlay(); } catch(eP) { _scnSegErr = "pick:" + eP.message; }
		}
		return 1;
	}

	function _tapAt(x, y)
	{
		_tapChoice = "";
		if(x < 0 && y < 0)
		{
			var pick = -x - 1;
			// M26：100+i = 直接点第 i 个选项（自动测试用，不用算坐标）。
			// M27：110=存档 111=读档 112=返回 113=开/关菜单
			// M30：114=打开历史 115=关闭历史
			// M31：116..118 = 存到槽 0/1/2，119..121 = 从槽 0/1/2 读
			// M39：127/128/129 = 设置面板的三行（间隔/字号/返回）
			if(pick >= 127 && pick <= 129)
			{
				_tapChoice = "set" + (pick - 127);
				return 1;
			}
			// M39：126 = 打开设置（等价于点菜单第 6 行）
			if(pick == 126)
			{
				_tapChoice = "mnu7";
				return 1;
			}
			// M45：140..151 = 点历史面板的第 0..11 行（跳回那一句）
			if(pick >= 140 && pick <= 151)
			{
				_tapChoice = "hist" + (pick - 140);
				return 1;
			}
			// M49：162 = 打开章节回览（等价点菜单第 8 行）
			if(pick == 162)
			{
				_tapChoice = "mnu8";
				return 1;
			}
			// M49：152..160 = 点章节回览的第 0..8 行，161 = 关闭
			if(pick >= 152 && pick <= 161)
			{
				_tapChoice = (pick == 161) ? "chap-1" : ("chap" + (pick - 152));
				return 1;
			}
			// M47：135..137 = 多人同屏的合成判据。真实剧本一时找不到两人
			// 同时在场的那一段，就自己造 elm 走**真 handler**：
			//   135 = 第二个人进来（应占 slot 1）
			//   136 = 第二个人换表情（应复用 slot 1，不新占层）
			//   137 = 第三个人进来（应占 slot 2）
			if(pick >= 135 && pick <= 137)
			{
				_tapChoice = "fgsyn" + (pick - 135);
				return 1;
			}
			// M46：134 = 清空已读（判据隔离用）
			if(pick == 134)
			{
				_tapChoice = "mnuclear";
				return 1;
			}
			// M46：133 = 打印已读落盘文件内容（诊断）
			if(pick == 133)
			{
				_tapChoice = "mnufile";
				return 1;
			}
			// M41：132 = 标记整本已读（测试/二周目模拟）
			if(pick == 132)
			{
				_tapChoice = "mnuall";
				return 1;
			}
			// M40：130 = 快速存档，131 = 快速读档（菜单第 6/7 行）
			if(pick == 130 || pick == 131)
			{
				_tapChoice = (pick == 130) ? "mnu5" : "mnu6";
				return 1;
			}
			// M38：125 = 自动开关（等价于点菜单第 5 行）
			if(pick == 125)
			{
				_tapChoice = "mnu4";
				return 1;
			}
			// M36：123 = 历史往上翻（更早），124 = 往下翻（更新）
			if(pick == 123 || pick == 124)
			{
				_tapChoice = (pick == 123) ? "histup" : "histdown";
				return 1;
			}
			// M35：122 = 快进开关（等价于点菜单第 4 行）
			if(pick == 122)
			{
				_tapChoice = "mnu3";
				return 1;
			}
			if(pick >= 116 && pick <= 121)
			{
				if(pick <= 118) { _slotMode = 0; _tapChoice = "slot" + (pick - 116); }
				else { _slotMode = 1; _tapChoice = "slot" + (pick - 119); }
				return 1;
			}
			if(pick >= 114 && pick <= 115)
			{
				_tapChoice = (pick == 114) ? "histopen" : "histclose";
				return 1;
			}
			if(pick >= 110 && pick <= 113)
			{
				_tapChoice = (pick == 113) ? "mnubtn" : ("mnu" + (pick - 110));
				return 1;
			}
			if(pick >= 100)
			{
				_tapChoice = "sel" + (pick - 100);
				return 1;
			}
			if(pick == 1 && _titleBtn2Ready == 1) _tapChoice = "continue";
			else if(pick == 0) _tapChoice = "begin";
			return 1;
		}
		// M259：真标题菜单先吃点击 —— 这一屏上除了 8 个按钮没有别的东西。
		// M272：进正文（`_scnActive==1`）之后，标题 UI 的命中区必须让位。
		// 标题那张 pimg 里有一个铺满全屏的 `@bg 0,0 1961×1198`，只要还在表里，
		// 正文里**每一次点击**都被它先吃掉（`_tapChoice` 变成 `title:...`），
		// 于是右下角「菜单」矩形永远轮不到 —— 点了没反应。
		if(_titleUiBuilt == 1 && _scnActive != 1 && _slotOpen == 0 && _histOpen == 0)
		{
			var hit = __titleUiHit(x, y);
			try { Debug.message("[tui-hit] x=" + x + " y=" + y + " hit=" + hit + " n=" + _titleUiRects.count); } catch(eH0) {}
			if(hit != "")
			{
				_tapChoice = "title:" + hit;
				var okA = __titleUiActivate(hit);
				try { Debug.message("[tui-act] " + hit + " ok=" + okA + " to=" + __titleUiActedTo + " err=" + __titleUiActErr); } catch(eA0) {}
				return 1;
			}
		}
		// M284：章节回览面板此前**只认测试用的 chap<i> 标签**，屏幕上怎么点
		// 都关不掉 —— 玩家一进回览就卡死（实测 800 帧里 300 帧冻在同一句）。
		// 行几何：正文行 y = 面板 y + 12 + 32*(i+1)，第 10 行是「× 关闭」。
		if(_chapOpen == 1)
		{
			if(x >= _chapX && x <= _chapX + _chapW && y >= _chapY && y <= _chapY + _chapH)
			{
				var ri = (y - (_chapY + _chapTop)) \ _chapRowH;
				if(ri >= 0 && ri < _chapCount) { _tapChoice = "chap" + ri; return 1; }
				if(ri >= _chapCount) { _tapChoice = "chap-1"; return 1; }
			}
			// 面板外点一下也算「关掉」：模态面板不该有「点哪儿都没反应」的死角。
			_tapChoice = "chap-1";
			return 1;
		}
		// M281：设置面板也要吃点击。此前它零命中判定 —— 点哪儿都穿透到
		// 正文（onPrimaryClick 照常推进），玩家看到的是「设置打不开、剧情
		// 自己往下跳」。行几何与槽面板一致：首行 y = 面板 y + 44。
		if(_setOpen == 1)
		{
			var si3 = 0;
			while(si3 < 3)
			{
				var ys = _setY + 44 + si3 * _setRowH;
				if(x >= _setX && x <= _setX + _setW
					&& y >= ys && y <= ys + _setRowH)
				{
					_tapChoice = "set" + si3;
					return 1;
				}
				si3 = si3 + 1;
			}
			if(x >= _setX && x <= _setX + _setW
				&& y >= _setY && y <= _setY + _setH)
			{
				_tapChoice = "set2";
				return 1;
			}
			// M289：点设置面板外面也关掉。此前只有面板内部能关，而面板外的
			// 点击会穿透到下一层（菜单/正文），玩家看到「设置开着、点哪儿都不对」。
			_tapChoice = "set2";
			return 1;
		}
		// M31：槽面板比历史面板更高一层（它是从菜单里点出来的二级面板）。
		if(_slotOpen == 1)
		{
			var si2 = 0;
			while(si2 < 3)
			{
				var sy = _slotY + 44 + si2 * _slotRowH;
				if(x >= _slotX && x <= _slotX + _slotW
					&& y >= sy && y <= sy + _slotRowH)
				{
					_tapChoice = "slot" + si2;
					return 1;
				}
				si2 = si2 + 1;
			}
			// M285：槽面板外面点一下 = 取消（别再让玩家只能硬选一个槽）。
			_tapChoice = "slotcancel";
			return 1;
		}
		// M30：历史面板是最高优先级的模态（盖在菜单之上）。
		if(_histOpen == 1)
		{
			if(x >= _histX && x <= _histX + _histW
				&& y >= _histY && y <= _histY + _histH)
			{
				_tapChoice = "histclose";
				return 1;
			}
			// M289：点面板外同样关。历史面板 560×520 盖住屏幕正中，
			// 之前面板外点击落空、面板留在最上层继续吃后续点击，
			// 表现为「菜单开得了、设置点不开」。
			_tapChoice = "histclose";
			return 1;
		}
		// M27：打开的面板优先吃点击（模态），其次菜单按钮。
		if(_menuOpen == 1)
		{
			// M274：面板画了十行（存档/读档/历史/快进/自动/快速存/快速读/
			// 设置/章节回览/返回），命中只算前四行时，下面六行「看得见、点不中」。
			var mi = 0;
			while(mi < 10)
			{
				var iy = _menuPanelY + 6 + mi * _menuItemH;
				if(x >= _menuPanelX && x <= _menuPanelX + _menuPanelW
					&& y >= iy && y <= iy + _menuItemH)
				{
					_tapChoice = "mnu" + mi;
					return 1;
				}
				mi = mi + 1;
			}
			// M285：点菜单外面 = 关掉。以前点哪儿都没反应，玩家以为卡死
			// （尤其存档后想直接回剧情，只能再点一次右下角「菜单」）。
			_tapChoice = "mnubtn";
			return 1;
		}
		if(_menuBtnReady == 1 && _menuOpen == 0)
		{
			if(x >= _menuBtnX && x <= _menuBtnX + _menuBtnW
				&& y >= _menuBtnY && y <= _menuBtnY + _menuBtnH)
			{
				_tapChoice = "mnubtn";
				return 1;
			}
		}
		// M26：选项菜单优先于标题按钮（菜单在剧情里，标题按钮在标题页）。
		if(_selActive == 1)
		{
			var si = 0;
			while(si < _selCount)
			{
				var oy = _selY + si * (_selH + _selGap);
				if(x >= _selX && x <= _selX + _selW && y >= oy && y <= oy + _selH)
				{
					_tapChoice = "sel" + si;
					return 1;
				}
				si = si + 1;
			}
		}
		if(_titleBtn2Ready == 1)
		{
			var w2 = _titleBtnW, h2 = _titleBtnH;
			var x2 = (this.owner.width - w2) / 2;
			if(x >= x2 && x <= x2 + w2 && y >= _titleBtn2Y && y <= _titleBtn2Y + h2)
			{
				_tapChoice = "continue";
				return 1;
			}
		}
		if(_titleBtnReady == 1)
		{
			if(x >= _titleBtnX && x <= _titleBtnX + _titleBtnW
				&& y >= _titleBtnY && y <= _titleBtnY + _titleBtnH)
			{
				_tapChoice = "begin";
				return 1;
			}
		}
		return 0;
	}

	// 玩家在标题页点了一下：拉起剧本。真机 start.ks 第一行就是 [sceneplay]。
	function _titleBegin()
	{
		if(_titleBtnPressed == 1) return 0;
		_titleBtnPressed = 1;
		try { kag.process("scenario/start.ks"); }
		catch(eB2) { _titleBtnErr = "" + eB2.message; }
		return 1;
	}

	// M4m：logo 单独一层。真实容器的第二大块就是 logo（442x188），
	// 背景走 base（最大块），两者用不同层，避免 loadPimg 互相覆盖。
	function __tryPimgLogo()
	{
		__pimgTried = 1;
		var pimg = "uipsd/cn/title_cn.pimg";
		try
		{
			if(!Storages.isExistentStorage(pimg)) { __logoErr = "missing"; return 0; }
			var bg = this.owner.fore.base;
			// 骨架 Layer 的构造是 (win, parent)，两个参数都给真对象。
			var lg = new Layer(this.owner, bg);
			__logoLayer = lg;
			var gid = lg._gid;
			if(gid === void || gid < 0) { __logoErr = "no-gid"; return 0; }
			var r = GalBoxVisual.loadPimg(gid, pimg, -2);
			if(r != 1) { __logoErr = "load-fail"; return 0; }
			var w = GalBoxVisual.imageWidth(gid);
			var h = GalBoxVisual.imageHeight(gid);
			// 居中基准优先用**窗口内尺寸**：base 层的 width/height 在图没铺开
			// 时可能只有图幅大小（夹具里是 16×16），拿它算居中会把 logo 推到负坐标。
			var bw = this.owner.width;
			var bh = this.owner.height;
			if(bw <= 0) bw = bg.width;
			if(bh <= 0) bh = bg.height;
			lg.setPos((bw - w) / 2, (bh - h) / 2, w, h);
			lg.visible = true;
			lg.opacity = 255;
			lg._syncVisual();
			__logoOk = 1;
			__logoW = w;
			__logoH = h;
			return 1;
		}
		catch(e8) { __logoErr = "" + e8.message; return 0; }
	}

		// M4v：真实立绘 = 一张画布 + 几十个分层 WebP。
	//   <storage>_0.txt   层表（UTF-16LE TSV：left/top/w/h/opacity/visible/id/group）
	//   <dir>/<stem>_0_<id>.tlg  每层一张图（本作里就是 WebP）
	// 这里只负责「读表 + 逐层建子层 + 交给宿主透传解码」，版面全按层表给的坐标。
	function __fgInPicks(arr, name)
	{
		for(var i = 0; i < arr.length; i++) if(arr[i] == name) return 1;
		return 0;
	}

	// M4x：`_info.txt` 的选层规则（`dress <名> diff <n> <层名>` /
	// `face <号> base <组>/<层名>`）。同一 dress 有多个 diff（手臂差分），
	// 真实游戏按当前动作挑；这里取**第一个出现的 diff**（和
	// tools/make_sprite_preview.py 的参考实现一致），保证可复现。
	// M6：层表里 "层名 -> layer_id"，用来判断某套服装的像素文件到底在不在。
	function __fgLayerId(body, name)
	{
		var rows = __fgSplitSep(body, "\n");
		for(var i = 0; i < rows.length; i++)
		{
			var ln = rows[i];
			if(ln == "") continue;
			var cr = ln.indexOf("\r");
			if(cr >= 0) ln = ln.substring(0, cr);
			var f = __fgSplitSep(ln, "\t");
			if(f.length < 10) continue;
			if(f[1] == name) return f[9];
		}
		return "";
    }

	// M263：`表情/表情` 这种「组名/组名」不能直接当层名用 —— 层表里那条
	// 是**组容器**（宽高 0 或整张立绘），挂上去会和身体层叠成一团。
	// 这里按组名找到容器拿组 id，再取该组里 visible=1 的那一层（默认表情）。
	function __fgGroupPickLayer(body, groupName)
	{
		var gid = "";
		var rows = __fgSplitSep(body, "\n");
		for(var i = 0; i < rows.length; i++)
		{
			var ln = rows[i];
			if(ln == "") continue;
			var cr = ln.indexOf("\r");
			if(cr >= 0) ln = ln.substring(0, cr);
			var f = __fgSplitSep(ln, "\t");
			if(f.length < 11) continue;
			if(f[1] == groupName && f[10] == "") { gid = f[9]; break; }
		}
		if(gid == "") return "";
		var first = "";
		for(var j = 0; j < rows.length; j++)
		{
			var l2 = rows[j];
			if(l2 == "") continue;
			var cr2 = l2.indexOf("\r");
			if(cr2 >= 0) l2 = l2.substring(0, cr2);
			var f2 = __fgSplitSep(l2, "\t");
			if(f2.length < 11) continue;
			if(f2[10] != gid) continue;
			if(f2[1] == groupName) continue;
			if(first == "") first = f2[1];
			if(f2[8] == "1") return f2[1];
		}
		return first;
	}

	// 某套服装（info 里 dress <名> diff 1 ...）的全部层名，只取 diff 1。
	function __fgDressLayerNames(ilines, key)
	{
		var out = [];
		var d = -1;
		for(var k = 0; k < ilines.length; k++)
		{
			var ln = ilines[k];
			if(ln == "") continue;
			var cr = ln.indexOf("\r");
			if(cr >= 0) ln = ln.substring(0, cr);
			var g = __fgSplitSep(ln, "\t");
			if(g.length < 5) continue;
			if(g[0] != "dress" || g[1] != key) continue;
			var dv = g[3] * 1;
			if(d < 0) d = dv;
			if(dv != d) continue;
			var dup = 0;
			for(var q = 0; q < out.length; q++) if(out[q] == g[4]) dup = 1;
			if(dup == 0) out.push(g[4]);
		}
		return out;
	}

	function __fgPickLayers(stem, dress, face, dir, body, pose)
	{
		var picks = [];
		var infoPath = "fgimage/" + stem + "_info.txt";
		if(!Storages.isExistentStorage(infoPath)) return picks;
		var info = Storages.readText(infoPath);
		if(info == "") return picks;
		var ilines = __fgSplitSep(info, "\n");
		// M6：老格式 .scn 里立绘只写得出 .stand 名，**没有** dress/face
		// （真实游戏这两项来自存档变量和剧本表达式）。那种情况下退回 info
		// 里的第一套：默认服装 + 默认表情，否则主线对白旁边一个人都没有。
		if(dress == "" || face == "")
		{
			// ⚠️ 不能盲取 info 第一条：有的服装（例如「裸」）的像素不在
			// 本目录的 "<stem>_0_<id>.tlg" 里，而在别的加工目录，盲取会
			// 挂出一具没有身体的头。这里逐套检查像素文件，挑第一套齐的。
			var dk = [];
			var fk = [];
			for(var z = 0; z < ilines.length; z++)
			{
				var lz = ilines[z];
				if(lz == "") continue;
				var cz = lz.indexOf("\r");
				if(cz >= 0) lz = lz.substring(0, cz);
				var gz = __fgSplitSep(lz, "\t");
				if(gz.length < 2) continue;
				var dupz = 0;
				if(gz[0] == "dress")
				{
					for(var q1 = 0; q1 < dk.length; q1++) if(dk[q1] == gz[1]) dupz = 1;
					if(dupz == 0) dk.push(gz[1]);
				}
				else if(gz[0] == "face")
				{
					for(var q2 = 0; q2 < fk.length; q2++) if(fk[q2] == gz[1]) dupz = 1;
					if(dupz == 0) fk.push(gz[1]);
				}
			}
			if(dress == "" && dk.length > 0)
			{
				dress = dk[0];
				for(var a = 0; a < dk.length; a++)
				{
					var dl = __fgDressLayerNames(ilines, dk[a]);
					var allOk = 1;
					if(dl.length == 0) allOk = 0;
					for(var b = 0; b < dl.length; b++)
					{
						var lidx = __fgLayerId(body, dl[b]);
						if(lidx == "") { allOk = 0; break; }
						if(GalBoxVisual.webpExists(dir + stem + "_0_" + lidx + ".tlg") == 0) { allOk = 0; break; }
					}
					if(allOk == 1) { dress = dk[a]; break; }
				}
			}
			if(face == "" && fk.length > 0) face = fk[0];
		}
		__fgPickDress = dress;
		__fgPickFace = face;
		var poseSel = (pose == "") ? 1 : (pose * 1);
		if(poseSel < 1) poseSel = 1;
		// 该 pose 在这套衣服里没有原画时（真包有不少衣服只有 diff 1），
		// 退回 diff 1 —— 有身子总比什么都没有强。
		{
			// M301：回退目标不能写死 1。芦花b 的四套衣服**只有 diff 3**
			// （`dress 仕事着 diff 3 甘味処服`），死退 1 会让 picks 里一套
			// 服装都选不出来 —— 服装参数被静默丢掉，只剩一张脸挂在屏上。
			// 正确做法：把这套衣服真有的 diff 列出来，优先 1，没有就取第一个。
			var hasPose = 0;
			var poseList = [];
			for(var kp = 0; kp < ilines.length; kp++)
			{
				var lp = ilines[kp];
				if(lp == "") continue;
				var cp = lp.indexOf("\r");
				if(cp >= 0) lp = lp.substring(0, cp);
				var gp = __fgSplitSep(lp, "\t");
				if(gp.length < 5 || gp[0] != "dress" || gp[1] != dress) continue;
				var dvp = gp[3] * 1;
				if(dvp == poseSel) hasPose = 1;
				var dupP = 0;
				for(var qp = 0; qp < poseList.length; qp++) if(poseList[qp] == dvp) dupP = 1;
				if(dupP == 0) poseList.push(dvp);
			}
			if(hasPose == 0 && poseList.length > 0)
			{
				poseSel = poseList[0];
				for(var qs = 0; qs < poseList.length; qs++)
					if(poseList[qs] == 1) { poseSel = 1; break; }
			}
		}
		var dressDiff = -1;
		for(var k = 0; k < ilines.length; k++)
		{
			var ln = ilines[k];
			if(ln == "") continue;
			// 层表/info 都是 CRLF：行尾的 \r 会黏在**最后一个字段**上，
			// 于是 picks 里成了 "髪かぶせ\r"，和层表的 "髪かぶせ" 永远不相等。
			var cr = ln.indexOf("\r");
			if(cr >= 0) ln = ln.substring(0, cr);
			var g = __fgSplitSep(ln, "\t");
			if(g.length < 4) continue;
			if(g[0] == "dress")
			{
				if(dress == "" || g[1] != dress) continue;
				// M278：`diff` 不是「身体 / 手臂差分」，是**姿势序号**。
				// 把两个 diff 都挂上，等于把两个姿势的原画叠在一起 —— 上面那张
				// 不透明原画会把下面那张拦腰切断（自验 f035/f299 实拍：黄色和服
				// 右侧一条笔直的硬边，头发也被切）。官方是「按当前 pose 选一套」，
				// pose 来自剧本 `options.pose`，一路传到这儿。
				var dv2 = g[3] * 1;
				if(dressDiff < 0) dressDiff = dv2;
				if(g.length < 5) continue;
				if(poseSel > 0 && dv2 != poseSel) continue;
				picks.push(g[4]);
			}
			else if(g[0] == "face")
			{
				if(face == "" || g[1] != face) continue;
				if(g.length < 4) continue;
				var fl = g[3];
				var grp = "";
				var si = fl.indexOf("/");
				if(si >= 0) { grp = fl.substring(0, si); fl = fl.substring(si + 1); }
				// 组名/组名 → 换成该组里默认可见的那一层。
				if(grp != "" && (fl == grp || __fgLayerId(body, fl) == ""))
				{
					var gp = __fgGroupPickLayer(body, grp);
					if(gp != "") fl = gp;
				}
				picks.push(fl);
			}
		}
		return picks;
	}

	var __fgHideByPrefix = 0;
	var __fgPickDress = "";
	var __fgPickFace = "";

	function __fgMountSprite(st, parentLayer, dress, face, pose, slotIdx)
	{
		__fgSpriteTried++;
		__fgErrCode = 1;
		var dir = "";
		var stem = st;
		var sl = __fgLastSlash(st);
		if(sl >= 0) { dir = st.substring(0, sl + 1); stem = st.substring(sl + 1); }
		var tbl = st + "_0.txt";
		if(!Storages.isExistentStorage(tbl)) { __fgErrs++; __fgErrCode = 2; __fgErrMsg = "no-table:" + tbl; return 0; }
		__fgErrCode = 3;
		var body = Storages.readText(tbl);
		if(body == "") { __fgErrs++; __fgErrCode = 4; __fgErrMsg = "empty-table:" + tbl; return 0; }
		__fgErrCode = 5;
		var picks = [];
		try { picks = __fgPickLayers(stem, dress, face, dir, body, pose); }
		catch(e)
		{
			GalBoxVisual.note("pickErr " + stem + ": " + e.message);
			__fgErrs++; __fgErrCode = 9; __fgErrMsg = "pick-err:" + e.message;
			return 0;
		}
		__fgPickCount = picks.length;
		__fgPicks = "";
		for(var qz = 0; qz < picks.length; qz++) __fgPicks += picks[qz] + "|";
		// picks 空说明「这套立绘没有可挂的层」（info 里没有对应服装/表情）。
		// 这时直接放弃，不要退化成「把所有层都 load 一遍」—— 那样既慢，
		// 也会把 0×0 的组占位层、目录不在本层表的加工层全撞出来报错。
		if(picks.length == 0)
		{
			__fgErrs++; __fgErrCode = 8;
			__fgErrMsg = "no-picks:" + stem + "/" + __fgPickDress + "/" + __fgPickFace;
			return 0;
		}
		var usePicks = 1;
		// M10：**层要复用**。以前每句对白都 new 一套三层，181 句跑完留下 79 个
		// 图层、每个都攥着整张 1920×1080 的像素（iOS 上必 OOM，快照也爆）。
		// 按 stem 建一个槽池：第 k 个要挂的层复用第 k 个旧层。
		// ⚠️ 不能写 global.xxx —— 类方法里那句会静默失败（踩过），挂 this 上。
		if(this._fgSlotPools === void) this._fgSlotPools = [];
		var poolKey = (slotIdx === void) ? 0 : slotIdx * 1;
		if(poolKey < 0) poolKey = 0;
		var slots = this._fgSlotPools[poolKey];
		if(slots === void) { slots = []; this._fgSlotPools[poolKey] = slots; }
		var rows = __fgSplitSep(body, "\n");
		var canvasW = 0, canvasH = 0, mounted = 0, skipped = 0;
		var keepIds = "";
		// M4w：1800×2550 的大画布得先塞进 1280×720 的窗口，否则立绘整个跑到屏幕外。
		// 真实游戏的缩放来自 Config/Macro（还没对齐），这里先用「画布高度恰好占满
		// 窗口高 + 水平居中」—— 能看见、尺寸可判，后续再拿真值校准。
		var winW = parentLayer.window.width;
		var winH = parentLayer.window.height;
		if(winW <= 0) winW = 1280;
		if(winH <= 0) winH = 720;
		var sc2 = 1;
		// M300：挂载顺序必须按 picks（语义顺序：身体 → 髪かぶせ → 表情），
		// **不能**按层表行序。芦花的层表把「髪かぶせ / 笑顔1」排在「私服」前面，
		// 按行序挂 = 身体最后画，眼睛和嘴整片被身体盖住 —— 实拍是一张
		// 没有五官的脸（f029/f030 都是）。picks 顺序来自 info 表，正是官方的
		// 「先穿衣服、再盖刘海、最后贴表情」。
		// 画布尺寸先单独扫一遍。⚠️ 表头行的第 5 列是**字面量 "width"**，
		// 用「f[4] 非空」判会把它当画布（canvasW="width"*1=0 → 缩放 1 →
		// 立绘整张铺到屏幕外）。画布行的特征是第一列（name）为空。
		{
			var gotCanvas = 0;
			for(var ci = 1; ci < rows.length && gotCanvas == 0; ci++)
			{
				var cl = rows[ci];
				if(cl == "") continue;
				var cf = __fgSplitSep(cl, "\t");
				if(cf.length < 6) continue;
				if(cf[1] != "") continue;           // 有层名 → 不是画布行
				canvasW = cf[4] * 1;
				canvasH = cf[5] * 1;
				if(canvasH > 0) sc2 = winH / canvasH;
				__fgScale = sc2;
				gotCanvas = 1;
			}
		}
		var offX = 0, offY = 0;
		try { offX = parentLayer.left * 1; if(isNaN(offX)) offX = 0; } catch(eOX) { offX = 0; }
		try { offY = parentLayer.top * 1; if(isNaN(offY)) offY = 0; } catch(eOY) { offY = 0; }
		var rowUsed = [];
		for(var ru = 0; ru < rows.length; ru++) rowUsed.push(0);
		for(var pi = 0; pi < picks.length; pi++)
		{
			var want = picks[pi];
			for(var i = 0; i < rows.length; i++)
			{
				if(rowUsed[i] == 1) continue;
				var line = rows[i];
				// ⚠️ 空串在 TJS2 里是空指针字符串，取 .length 必崩 —— 只用 == 比较。
				if(line == "") continue;
				var f = __fgSplitSep(line, "\t");
				if(f.length < 11) continue;
				if(f[1] != want) continue;
				rowUsed[i] = 1;
				var lid = f[9];
				if(lid == "") continue;
				// 组占位层（"表情" 组、0×0）没有像素文件，先跳过再谈解码。
				if(f[4] == "0" || f[5] == "0") { skipped++; continue; }
				var sub = void;
				if(mounted < slots.length) sub = slots[mounted];
				else { sub = new Layer(parentLayer.window, parentLayer); slots.push(sub); }
				if(sub === void) { skipped++; continue; }
				// 缩放要在建层时一次算好（宿主的层几何是绝对值，平台按它摆图）。
				// M301：站位。父层（角色层）的 left/top 是剧本给的 xpos/ypos，
				// 子图坐标是窗口绝对坐标，所以偏移得在这里加 —— 两人同屏时
				// 一个 -240 一个 +240，才分得开。
				sub.left = f[2] * 1 * sc2 + (winW - canvasW * sc2) / 2 + offX;
				sub.top = f[3] * 1 * sc2 + offY;
				sub.width = f[4] * 1 * sc2;
				sub.height = f[5] * 1 * sc2;
				sub.opacity = f[7] * 1;
				var gid = GalBoxVisual.loadWebp(sub._gid, dir + stem + "_0_" + lid + ".tlg");
				if(gid != 1) { skipped++; if(__fgErrCode < 6) __fgErrCode = 6; __fgSubLayers.push(sub); continue; }
				__fgErrCode = 7;
				if(usePicks == 1 || f[8] == "1") sub.forceVisible(1);
				__fgSubLayers.push(sub);
				// M277：这一轮真正挂上去的层，最后要作为「保留清单」交给宿主，
				// 把同角色上一套衣服/上一张脸收掉。
				keepIds = keepIds + sub._gid + ",";
				mounted++;
			}
		}
		// 这次只挂到 mounted 层，后面的旧槽必须收起来，否则上一套衣服的
		// 手臂会留在屏幕上。
		for(var z = mounted; z < slots.length; z++) slots[z].forceVisible(0);
		// M277：槽池是「每个 Conductor 一份」，主/副两条路互不可见 ——
		// 只收本池的余槽收不干净。交给宿主按「角色前缀 + 本轮保留清单」兜底。
		try
		{
			if(GalBoxVisual !== void)
			{
				var hb = GalBoxVisual.hideFgExcept(dir + stem + "_0_", keepIds);
				if(hb > 0) __fgHideByPrefix = __fgHideByPrefix + hb;
			}
		}
		catch(eHf) { __fgErrMsg = "hide:" + eHf.message; }
		__fgPoolSlots = slots.length;
		__fgCanvasW = canvasW;
		__fgCanvasH = canvasH;
		__fgMounted += mounted;
		__fgSkipped += skipped;
		__fgRows = rows.length;
		return mounted;
	}

	function __syshookFallbackFor(hn)
	{
		if(hn == "title.logo" || hn == "title.start" || hn == "title.loop"
			|| hn == "title.movie" || hn == "title.extra")
			return "image/sys/title_bg_cn.png";
		if(hn == "first.logo")
			return "image/sys/title_bg_cn.png";
		return "";
	}

	function __installCompatTags(force = 0)
	{
		if(__compatInstalled == 1 && force != 1) return;
		var h = void;
		// M184c：**字典和上下文必须一起换**。
		//
		// 官方 KAG3 demo（KAG 3.32）的 KAGWindow 上没有 `handlers` 成员，
		// 所以本函数原来整段早退 —— 兼容标签（bg/bgm/se/playvoice/select/next…）
		// 一个都没装上。只把 `h` 换到 kag.mainConductor.handlers 而不换上下文
		// 会把表装进「没人派发」的对象里，REALPLAY 实测 first.ks 直接
		// `Member "bg" does not exist`。所以这里引一个 `ctx`：装到哪张表，
		// 就把 `incontextof` 绑到谁身上（下面 5 处已经全部用 ctx）。
		var ctx = this;
		try { h = ctx.handlers; } catch(e) { h = void; }
		if(h === void)
		{
			try { h = kag.mainConductor.handlers; ctx = kag.mainConductor; }
			catch(e4) { h = void; }
		}
		if(h === void) return;
		__compatInstalled = 1;
		// M255：标题 UI 在 msgon 之后再搭（msgon 是 *title_start 的最后一个
		// 标签，此前 [clearlayers]/[syspage] 已经全部跑完）。这一步放在
		// 覆盖表安装之前，保证 h[nm] 还是游戏自己的实现。
		try { __wrapLateTag(h, "msgon"); } catch(eW1) {}
		try { __wrapLateTag(h, "syspage"); } catch(eW2) {}
		// `.asd`（动画序列）里的 loadcell / loop / copy 同样是 KAGParser /
		// AnimationLayer 的原生标签，不在 handler 表里，先收成空操作。
		//
		// ⚠️ 两轮实测换来的结论（run 46366027088 / 46368722970）：
		//   1) handlers 字典是 mainConductor 与 extraConductor **共用**的同一个
		//      对象，`incontextof ctx` 在安装那一刻就把上下文固定下来 ——
		//      先装的是谁，bg 就写到谁身上；
		//   2) 在**类方法里**给 `global.xxx` 写成员会静默失败（try 全吞），
		//      所以「写全局再读」这条路根本不通，诊断位连续几轮都是 0。
		// 结论：状态一律放实例成员，绑定一律用 `incontextof ctx`；
		// open()（只有主 Conductor 会调）用 force=1 强制重绑一次，
		// 保证最终生效的上下文一定是主 Conductor。
		// M3h：真实 first.ks 开头的标签面。这些在官方核心包（MainWindow
		// getHandlers）里也没有——它们要么是游戏侧宏，要么由官方
		// KAGParser.tjs 特判；我们的解析器不做特判，就在这里收成显式
		// 语义（能记的记、能清的清），让真实剧本不再抛
		// 「タグ/マクロ X は存在しません」而中断整链。
		// M17：剧情每句都带 voice（scn005 181 句 181 条 [playvoice]），
		// 官方核心包没有这个 handler，于是 181 句全被兜底静默吃掉 ——
		// 玩家看到对白，却一句都听不见。
		// M17：ScnEngine 输出的音频 cue 用的是 KAG 原生的 playbgm / playse /
		// playvoice / stopse / bgmvolume，核心包里一个都没有 —— 不接管就
		// 直接抛「タグ X は存在しません」，整条剧情链断在第一句。
		var names = ["bg", "bgm", "se", "playvoice", "stopvoice", "save", "load",
			"playbgm", "playse", "stopse", "bgmvolume",
			"loadcell", "loop", "copy",
			"linemode", "textwrite", "beginskip", "skip", "endskip",
			"fg", "fg2", "fg3",
			// M301：`[image]`（事件 CG / 上下黑边 bar / base 层整图）。
			// 之前根本不在这个表里 → 连 handler 都不会被装上，标签落到
			// Conductor 后静默无事发生，事件 CG 那几拍就是纯空屏。
			"image",
			"cancelskip", "clearallmacro", "syshook", "sysjump", "emb", "call",
							"end",
			// M4g：真实 title.ks 实测缺的 5 个（用 handlers 表逐个问出来的，
			// 不是猜的）：sysinit / syscurrent / init / clearlayers / select。
			// 它们都属于「窗口/图层状态重置」这一类，先按状态标签记账，
			// 真语义等 L2 做标题画面时再补。
			"sysinit", "syscurrent", "init", "clearlayers", "select",
			// M4y：真实 start.ks 的剧情入口；不在官方 handler 表里。
			"sceneplay",
			// M129d：真游戏进正文的**唯一**入口（start.ks 的 *jump 段）。
			"next",
			// 同一件事的三个写法：scenestart（*envstart 段）/ exit（宏 ゲーム開始）
			// 都带 storage，语义都是「换到这本剧本」。缺了它们，真包的
			// start.ks 无论走哪条分支都到不了正文。
			"scenestart", "exit",
			// M129d：宏「ゲーム開始」的正文是这三句 →
			//     [eval delete tf.afterstory]
			//     [set name='tf.start_storage' value=%storage]
			//     [exit storage=%storage target="*jump"]
			// 我们既没有 set 也没有 eval，于是 tf.start_storage 永远没被赋值，
			// `[scenestart storage=&tf.start_storage]` 必然是空 → 播不到正文。
			"set", "eval",
			// M243：custom.ks 头部三连（[selopt][historyopt][meswinopt]）是真包
			// 进标题菜单的**必经之路**：kag.process("custom.ks") 实测走到
			// `[selopt]` 就 SIGSEGV（游戏侧 handler 内部炸）。这三条只是把
			// 「选择项文字样式 / 历史窗样式 / 消息窗样式」记进配置，先按
			// 状态标签接住，让流程能走到 *title_start 去看 UI 到底出不出。
			"selopt", "historyopt", "meswinopt",
			// M249：转场三件套先当 no-op。
			// 真包 [begintrans] 会铺一层满屏白幕，等 [endtrans]/[systrans] 收；
			// 而 _endTrans 内部（KAGEnvironment.tjs:doCommand）在本次实测里
			// 必然抛 `Cannot convert ((int)13 to Object)`，于是白幕永远不撤，
			// 标题图被盖死（自验帧 fill=1 / imgs=0）。
			// 转场是纯视觉效果，这里直接跳过：图层照旧加载，画面就是终态。
			"begintrans", "endtrans", "systrans",
			// M265：custom.ks:70 的 `[syscover time=500 visible=false]`（KAGEX 的
			// 「系统封面」开关）。不在表里时 Conductor 会把它当未知标签派发，
			// 抛 `Cannot convert ((int)1 to Object)` 并打出「致命的なエラー」，
			// 把 *caution 整段判死 —— 玩家点第一下要等两次报错才进正文。
			// 它只是「盖一层系统幕」，无剧情副作用，收成空操作。
			"syscover",
			// M244：addSysScript（KAGEX 系统跳转表注册）
			"addSysScript",
			// 真包 .scn 段里大量出现、官方核心表里没有的「时序/动画」标签。
			// 缺一个就整段播死（`__scn_seg.ks` 行 2 的 delayrun 就是第一刀）。
			"delayrun", "delaywait", "nowait2", "waittrigger", "cancelwaittrigger",
			// M129f：`[dialog name=scenemode]`。它由游戏自己的
			// DialogModeManager 接管，而那个管理器在我们骨架上初始化即失败
			// （`...: scenemode`），并把整局报成「致命的なエラー」——
			// 剧情其实已经播完。收成记账标签，让流程干净收尾。
			"dialog",
			"queuemotion", "waitmotion", "stopmotion", "motionplay",
			// M4h：真实 title.ks 第 16~17 行的 `[stopbgm] [stopvideo]`。
			// 它们在官方 handler 表里**有**条目，但骨架 MainWindow 没有
			// 对应的停止面，真分发时炸 `Member "stop" does not exist`。
			// open() 里是 force=1，所以这三条会被我们强制接管。
			"stopbgm", "stopvideo", "video",
			// M260：`[ev file=attention notrans]`（custom.ks:63，*caution 段）。
			// 官方分发进来必抛 `Cannot convert ((int)3 to Object)`，
			// Conductor.onError 把整条链判成「致命的なエラー」并停在这里 ——
			// 之后不管怎么点，curStorage/curLine 都停在这一处。
			// `[ev]` 是「提示层（attention）」开关，属于视觉效果，先记账。
			"ev",
			// M260：`[wait time=9000]`。官方 wait 走 Conductor.wait 的时间轴，
			// 在我们的骨架里抛 `Cannot convert ((int)1 to Object)`
			// （custom.ks:70 就是它），一拍就判死。我们的节奏是「一拍一段」，
			// 等待由点击驱动，不需要时间轴。
			"wait",
			// M260：真包自定义宏（scenario/macro.ks）—— 正文入口，见上面的 handler。
			"ゲーム開始"];
		__lateCtx = ctx;
		var i = 0;
		while(i < names.count)
		{
			var nm = names[i];
			// M196h：syscurrent / sysinit / dialog 游戏侧有真实现
			//（SystemManager.kagCurrent / DialogModeManager，入口在
			// SystemManager 构造里 addKagHandler 注册）。骨架把这三条
			// no-op 覆盖后，[syscurrent name="title"] 永远不切 Dialog，
			// 标题菜单按钮就一个都不显示。force=1 时保留游戏侧 handler；
			// 仅当游戏侧没注册（h[nm] === void）才装 no-op 兜底。
			// M235：syshook 也从 gameOwned 里摘出来。游戏侧虽然注册了
			// tagSyshook，但实测它什么也不做（标题页 title.init 钩子不触发，
			// custom.ks *title / *title_start 永不执行 → [syspage uiload] 不跑
			// → 标题菜单按钮一个都不显示）。交回我们的实现：查
			// global.__sysHooks / kag.sysHooks / SystemHook._map 三张表并调用。
			var gameOwned = (nm == "syscurrent" || nm == "sysinit" || nm == "dialog") ? 1 : 0;
			if((force == 1 && gameOwned == 0) || h[nm] === void)
			{
				// M3d：从「只记状态」升级为「真调官方后端」——
				//   bg  → owner.getLayerFromElm(elm).loadImages(elm)（图层侧收图）
				//   bgm → owner.bgm.play(elm)（BGM.play，含 loop / 停止旧音轨）
				//   se  → owner.se[+elm.buf].play(elm)（SE.play）
				// 失败只记账不抛：商业游戏脚本里标签很多，一条挂掉不该中断全链。
				if(nm == "bg")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : elm.storage;
						__bgCalls++;
						__bgStorage = st;
						// M42：真实换场也记一笔 —— 读档要靠它把画面重新支起来。
						// 记在 conductor 字段上，不碰 global 表：那边缺键返 void，
						// 对 void 取下标会抛（踩过三次）。
						try { this._lastBgShown = st; } catch(eBgT) {}
						try { GalBoxVisual.noteBgShown(st); } catch(eBgN) {}
						// M19：换场转场。time>0 就走淡入的记一笔，trans= 名字
						// 也记下来 —— 70 730 次换场以前连「有转场」这件事都没
						// 传到这里（ScnEngine 转换时把它丢了）。
						if(elm.time !== void && +elm.time > 0)
						{
							_transCalls++;
							_transMs = +elm.time;
						}
						if(elm.trans !== void) _transMethod = "" + elm.trans;
						try
						{
							// ⚠️ `bg` 是游戏侧宏，标签上没有 layer 属性；官方
							// getLayerFromElm 直接读 elm.layer，void 时落到 `layer[0]`
							// 抛 `Cannot convert the variable type ((void) to Object)`。
							// 补一个 layer="base" 的 elm 代理（page 缺省 fore）再查。
							var e2 = %[];
							e2.page = (elm.page === void) ? "fore" : elm.page;
							e2.layer = (elm.layer === void) ? "base" : elm.layer;
							var layer = this.owner.getLayerFromElm(e2);
							// M28：事件 CG 差分。`.scn` 的 "ev302aa" 在 archive 里
							// 没有同名文件 —— 它是 evimage/ev302a.pimg 的命名块 "Aa"，
							// 官方 loadImages 只会去找 ev302aa.png 然后静默失败，
							// 屏幕上就是一段黑。这里先问宿主「这个名字是不是某个
							// pimg 的命名块」，是就直接透传那一块。
							var pm = "";
							try { pm = "" + GalBoxVisual.bgPimgBlock(st); }
							catch(ePM) { pm = ""; }
							if(pm != "")
							{
								var pbar = pm.indexOf("|");
								var ppath = pm.substring(0, pbar);
								var pidx = pm.substring(pbar + 1, pm.length - pbar - 1) * 1;
								if(GalBoxVisual.loadPimg(layer._gid, ppath, pidx) == 1)
								{
									var bw = this.owner.width;
									var bh = this.owner.height;
									if(bw <= 0) bw = 1280;
									if(bh <= 0) bh = 720;
									var iw = GalBoxVisual.imageWidth(layer._gid);
									var ih = GalBoxVisual.imageHeight(layer._gid);
									if(iw > 0 && ih > 0)
									{
										// 原版背景是「铺满窗口、居中裁切」，
										// 缩小时也不许留黑边。
										var scv = bw / iw;
										var sch = bh / ih;
										if(sch > scv) scv = sch;
										var dw = iw * scv, dh = ih * scv;
										layer.setPos((bw - dw) / 2, (bh - dh) / 2, dw, dh);
									}
									layer.visible = true;
									layer.opacity = 255;
									layer._syncVisual();
									__bgLoads++;
									__bgW = iw;
									__bgH = ih;
									return 0;
								}
							}
							layer.loadImages(elm);
							// M22：把这次换场要用的过渡告诉平台（宿主只传，不做动画）。
							if(elm.time !== void && +elm.time > 0)
							{
								try
								{
									GalBoxVisual.setLayerTransition(layer._gid, +elm.time,
										(elm.trans === void) ? "" : "" + elm.trans);
								} catch(eTR) {}
							}
							__bgW = layer.imageWidth;
							__bgH = layer.imageHeight;
							__bgLoads++;
						}
						catch(e) { __bgLoadErrs++; __bgErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				// M4t：立绘三个层。写法与 bg 完全相同（getLayerFromElm + loadImages），
				// 只有默认层名不同。**一名字一 handler**：M4h 踩过「用一个 handler
				// 靠闭包里的 nm 区分」的坑 —— `incontextof ctx` 下 while 的局部变量
				// 拿不到，运行时报 `Member "nm" does not exist`。
				// M301：`[image]` —— 事件 CG / 上下黑边 bar / base 层整图。
				// 和 `[bg]` 一样「铺满窗口、居中裁切」，但**按 layer 名各占一层**，
				// 这样 CG 不会把背景顶掉，bar 也不会盖住立绘。
				else if(nm == "image")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : elm.storage;
						__imgSeen++;
						if(st == "") return 0;
						try
						{
							var lname = (elm.layer === void) ? "img" : ("" + elm.layer);
							if(_imgLayerNames === void) { _imgLayerNames = []; _imgLayerList = []; }
							var lay = void;
							for(var q = 0; q < _imgLayerNames.length; q++)
								if(_imgLayerNames[q] == lname) lay = _imgLayerList[q];
							if(lay === void)
							{
								lay = new Layer(this.owner, null);
								_imgLayerNames.push(lname);
								_imgLayerList.push(lay);
							}
							// KAG3 的 Layer.loadImages 收的是 **storage 字符串**
							// （不是 elm 对象）；给对象会静默不加载。
							lay.loadImages(st);
							// `[image]` 是「按原尺寸摆一张图」：上下黑边 bar
							// （1920×129）必须原样贴在顶部/底部，不能被
							// 「铺满窗口」拉到 16074×1080（那会把整屏顶掉）。
							// 位置取 left/top 属性，缺省 (0,0)。
							var iw = lay.imageWidth;
							var ih = lay.imageHeight;
							if(!(iw > 0) || !(ih > 0)) { iw = lay.width; ih = lay.height; }
							if(iw > 0 && ih > 0)
							{
								var px = (elm.left === void) ? 0 : (+elm.left);
								var py = (elm.top === void) ? 0 : (+elm.top);
								lay.setPos(px, py, iw, ih);
							}
							lay.forceVisible(1);
							try { lay._syncVisual(); } catch(eSv) {}
							__imgLoads++;
						}
						catch(e) { __imgErrs++; __imgErrMsg = "image:" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "fg")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : elm.storage;
						__fgCalls++;
						__fgStorage = st;
						// M44：读档要把立绘也摆回去。只记最近一次（真实剧本里
						// 同屏最多两人，先恢复「最后一个说话的人」，多人留到下一节）。
						var _fd = (elm.dress === void) ? "" : "" + elm.dress;
						var _ff = (elm.face === void) ? "" : "" + elm.face;
						// M47：先算槽再记账 —— M48 要把「这是第几层」一起写进 meta。
						var _fk = st;
						try { _fk = "" + GalBoxVisual.fgCharKey(st); } catch(eFK) {}
						var _slot = this._pickFgSlot(_fk);
						_fgSlotUsed = _slot;
						try { this._lastFgShown = st; } catch(eFgA) {}
						try { this._lastFgDress = _fd; } catch(eFgB) {}
						try { this._lastFgFace = _ff; } catch(eFgC) {}
						try { GalBoxVisual.noteFgShown(st, _fd, _ff, _slot); } catch(eFgD) {}
						try
						{
							var e2 = %[];
							e2.page = (elm.page === void) ? "fore" : elm.page;
							e2.layer = (elm.layer === void) ? "fg" : elm.layer;
							// M4u：**三个立绘层必须真的是三层**。实测 getLayerFromElm 对
							// "fg2"/"fg3" 返回同一个层（MainWindow 层表里没这两个名字，落到缺省层）
							// → 三张图互相覆盖，只剩最后一张。改自建层，并长期引用（Layer.finalize()
							// 一 GC 就把层删了）。
							// M47：按角色挑层 —— 同一个人换表情留在原层，
							// 另一个人进来占下一层，两人同屏才画得出来。
							// （槽在函数开头就算好了，这里只管选层。）
							if (_fgLayer === void) _fgLayer = new Layer(this.owner, null);
							if (_fgLayer2 === void) _fgLayer2 = new Layer(this.owner, null);
							if (_fgLayer3 === void) _fgLayer3 = new Layer(this.owner, null);
							var layer = _fgLayer;
							if(_slot == 1) layer = _fgLayer2;
							else if(_slot == 2) layer = _fgLayer3;
							// ⚠️ 这里**不能再**写 var layer = this.owner.getLayerFromElm(e2);
							// —— 那会把自建层覆盖回缺省层（M4u 踩过一次）。
							// M4u：立绘坐标由剧本给（left/top），真实 [fg] 也这么写；
							// 必须赶在 loadImages 之前设好，否则第一次铺图按旧坐标。
							if (elm.left !== void) layer.left = elm.left;
							if (elm.top !== void) layer.top = elm.top;
							if(st != "" && st.length >= 7 && st.substring(0, 7) == "fgimage")
							{
								// M4v：真实立绘走分层拼合，不再当单张图铺。
								__fgMountSprite(st, layer,
									(elm.dress === void) ? "" : "" + elm.dress,
									(elm.face === void) ? "" : "" + elm.face,
									(elm.pose === void) ? "" : "" + elm.pose,
									_slot);
							}
							else
							{
								layer.loadImages(elm);
							// M4t：**图挂上了还得露出来**。官方 GraphicLayer 在
							// loadImages 之后由 KAG 的 show/visible 链路点亮，骨架这条
							// 链不存在 → 实测 fg 层 visible=false，平台一个像素都不画。
							// 不能写 `layer.visible = true`：AnimationLayer 用
							// `property visible { getter(){ return super.visible; } }`（只读）
							// 覆写了它，赋值抛异常被 catch 吞掉，层永远隐藏。
							// 也不能只改宿主 —— _syncVisual 每次都按骨架的 visible 重发
							// 一遍 visible=0，把宿主侧改动盖回去。所以走骨架自己的
							// forceVisible（_syncVisual 会认 _forceVis）。
								layer.forceVisible(1);
							}
							__fgLoads++;
						}
						catch(e) { __fgErrs++; __fgErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "fg2")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : elm.storage;
						__fgCalls++;
						__fgStorage = st;
						try
						{
							__fgCalls2++;
							var e2 = %[];
							e2.page = (elm.page === void) ? "fore" : elm.page;
							e2.layer = (elm.layer === void) ? "fg2" : elm.layer;
							// M4u：**三个立绘层必须真的是三层**。实测 getLayerFromElm 对
							// "fg2"/"fg3" 返回同一个层（MainWindow 层表里没这两个名字，落到缺省层）
							// → 三张图互相覆盖，只剩最后一张。改自建层，并长期引用（Layer.finalize()
							// 一 GC 就把层删了）。
							if (_fgLayer2 === void) _fgLayer2 = new Layer(this.owner, null);
							var layer = _fgLayer2;
							// M4u：立绘坐标由剧本给（left/top），真实 [fg] 也这么写；
							// 必须赶在 loadImages 之前设好，否则第一次铺图按旧坐标。
							if (elm.left !== void) layer.left = elm.left;
							if (elm.top !== void) layer.top = elm.top;
							layer.loadImages(elm);
							// M4t：**图挂上了还得露出来**。官方 GraphicLayer 在
							// loadImages 之后由 KAG 的 show/visible 链路点亮，骨架这条
							// 链不存在 → 实测 fg 层 visible=false，平台一个像素都不画。
							// 不能写 `layer.visible = true`：AnimationLayer 用
							// `property visible { getter(){ return super.visible; } }`（只读）
							// 覆写了它，赋值抛异常被 catch 吞掉，层永远隐藏。
							// 也不能只改宿主 —— _syncVisual 每次都按骨架的 visible 重发
							// 一遍 visible=0，把宿主侧改动盖回去。所以走骨架自己的
							// forceVisible（_syncVisual 会认 _forceVis）。
							layer.forceVisible(1);
							__fgLoads++;
						}
						catch(e) { __fgErrs++; __fgErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "fg3")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : elm.storage;
						__fgCalls++;
						__fgStorage = st;
						try
						{
							__fgCalls3++;
							var e2 = %[];
							e2.page = (elm.page === void) ? "fore" : elm.page;
							e2.layer = (elm.layer === void) ? "fg3" : elm.layer;
							// M4u：**三个立绘层必须真的是三层**。实测 getLayerFromElm 对
							// "fg2"/"fg3" 返回同一个层（MainWindow 层表里没这两个名字，落到缺省层）
							// → 三张图互相覆盖，只剩最后一张。改自建层，并长期引用（Layer.finalize()
							// 一 GC 就把层删了）。
							if (_fgLayer3 === void) _fgLayer3 = new Layer(this.owner, null);
							var layer = _fgLayer3;
							// M4u：立绘坐标由剧本给（left/top），真实 [fg] 也这么写；
							// 必须赶在 loadImages 之前设好，否则第一次铺图按旧坐标。
							if (elm.left !== void) layer.left = elm.left;
							if (elm.top !== void) layer.top = elm.top;
							layer.loadImages(elm);
							// M4t：**图挂上了还得露出来**。官方 GraphicLayer 在
							// loadImages 之后由 KAG 的 show/visible 链路点亮，骨架这条
							// 链不存在 → 实测 fg 层 visible=false，平台一个像素都不画。
							// 不能写 `layer.visible = true`：AnimationLayer 用
							// `property visible { getter(){ return super.visible; } }`（只读）
							// 覆写了它，赋值抛异常被 catch 吞掉，层永远隐藏。
							// 也不能只改宿主 —— _syncVisual 每次都按骨架的 visible 重发
							// 一遍 visible=0，把宿主侧改动盖回去。所以走骨架自己的
							// forceVisible（_syncVisual 会认 _forceVis）。
							layer.forceVisible(1);
							__fgLoads++;
						}
						catch(e) { __fgErrs++; __fgErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "bgm")
					h[nm] = function(elm) {
						__bgmCalls++;
						try
						{
							this.owner.bgm.play(elm);
							__bgmPlaying = "" + this.owner.bgm.playingStorage;
							// M43：读档要把同一首重新放起来 —— 静音接着读剧情很怪。
							try { this._lastBgmShown = "" + elm.storage; } catch(eBgB) {}
							try { GalBoxVisual.noteBgmShown("" + elm.storage); } catch(eBgC) {}
							// M12：真出声的口子。BGM.tjs 里的 KAGWaveSoundBuffer
							// 覆写了 play，骨架的 WaveSoundBuffer.play 未必被调到，
							// 所以在这里直接喊宿主：storage + 音量 + 循环。
							try
							{
								GalBoxSound.play(
									(elm.storage === void) ? "" : "" + elm.storage,
									(elm.volume === void) ? -1 : +elm.volume,
									(elm.loop === void) ? 1 : (+elm.loop ? 1 : 0));
							} catch(eSound) {}
						}
						catch(e) { __bgmErrs++; __bgmErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "stopbgm")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "stopbgm";
						__stopbgmCalls++;
						try { this._lastBgmShown = ""; } catch(eBgD) {}
						try { GalBoxVisual.noteBgmShown(""); } catch(eBgE) {}
						try { GalBoxSound.stop(
							(elm.storage === void) ? "" : "" + elm.storage); } catch(eS3) {}
						// 视频面（Movie 引擎）M4 才做；这里只保证链路不断。
						return 0;
					} incontextof ctx;
				else if(nm == "stopvideo")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "stopvideo";
						__stopvideoCalls++;
						// 视频面（Movie 引擎）M4 才做；这里只保证链路不断。
						return 0;
					} incontextof ctx;
				else if(nm == "video")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "video";
						__videoCalls++;
						// 视频面（Movie 引擎）M4 才做；这里只保证链路不断。
						return 0;
					} incontextof ctx;
				else if(nm == "clearallmacro")
					h[nm] = function(elm) {
						__compatNoops++;
						__macroDic = %[];
						__macroDic = %[];
						return 0;
					} incontextof ctx;
				// M3m：`[end]` 不在官方 KAG3 核心 handler 表里（getHandlers 无 end），
				// 但它是商业脚本最常见的收尾标签 —— 官方 KAG 里由 KAGEX/游戏侧
				// 宏提供。sysjump 真接通后第一次执行到 title.ks 的 [end] 就撞
				// 「タグ/マクロ "end" は存在しません」。语义按「结束当前剧本」处理：
				// 清调用栈 + 把位置推到文本末尾，下一拍 getNextTag 返回 void，
				// Conductor 走正常终止路径（timer 关、status=mStop）。
				else if(nm == "end")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "end";
						__callDepth = 0;
						if(typeof __scText == "String") __scPos = __scText.length;
						return 0;
					} incontextof ctx;
				// M3m：`[sysjump from="…" to="…"]` = 系统级跳转（换剧本、清调用栈）。
				// 官方语义里 from 只是「你从哪来」的标记，真正起作用的是 to：
				// 切到 `scenario/<to>.ks` 并从头执行。KAG 里 sysjump 不返回，
				// 所以这里顺手把调用栈清空（否则 title 里的 [ret] 会回到首屏）。
				// M244：`[addSysScript name=… storage=… target=…]` —— KAGEX 的
				// 系统级跳转表。真包 main/custom.ks 顶部注册 16 条：
				//   game→start、logo→custom.ks *syslogo、
				//   title.from.game→custom.ks *title、
				//   title.from.logo→title.ks *start ……（详见 main/custom.ks）
				// 不认这张表，[sysjump from="title" to="game"] 就会按字面去
				// 找 game.ks，落到别的同名脚本上；标题菜单的入口
				// title.from.game→custom.ks *title 也就永远不会发生。
				else if(nm == "addSysScript")
					h[nm] = function(elm) {
						__sysScriptAdds++;
						var sname = (elm.name === void) ? "" : ("" + elm.name);
						var sstor = (elm.storage === void) ? "" : ("" + elm.storage);
						var starg = (elm.target === void) ? "" : ("" + elm.target);
						if(sname != "")
						{
							__sysScripts[sname] = %[ storage: sstor, target: starg ];
							__sysScriptLast = sname;
						}
						return 0;
					} incontextof ctx;
				else if(nm == "sysjump")
					h[nm] = function(elm) {
						__sysjumpCalls++;
						__compatNoops++;
						__compatLast = "sysjump";
						// M196：`[sysjump ... cond=表达式]` —— cond 为假时不跳。
						// title.ks *restore 的
						//   [sysjump from="game" to="scenemode" cond=tf.recollect]
						// 就是被这里漏掉 cond：tf.recollect=0 时仍无条件跳 scenemode，
						// 标题页永远回不去。和 [jump cond=] 同一套求值。
						var cnd = (elm.cond === void) ? "" : ("" + elm.cond);
						if(cnd != "")
						{
							var cv = 0;
							try { cv = this.__scEvalExp(cnd); } catch(eJC) { cv = 0; __sysjumpCondErr = "" + eJC.message; }
							if(cv != 1) { __sysjumpCondSkips++; return 0; }
						}
						var to = (elm.to === void) ? "" : "" + elm.to;
						__sysjumpTo = to;
						if(to == "") { __sysjumpErrs++; __sysjumpErrMsg = "no-to"; return 0; }
						// M244：先查 addSysScript 表（KAGEX 语义）。
						// 命名规则：`<to>.from.<from>`，没有再退回 `<to>`。
						var jfrom = (elm.from === void) ? "" : ("" + elm.from);
						var jsk = void;
						if(jfrom != "")
						{
							try { jsk = __sysScripts[to + ".from." + jfrom]; }
							catch(eK1) { jsk = void; }
						}
						if(jsk === void)
						{
							try { jsk = __sysScripts[to]; } catch(eK2) { jsk = void; }
						}
						try { Debug.message("[sj] to=" + to + " from=" + jfrom + " found=" + (jsk === void ? 0 : 1) + " st=" + ((jsk === void) ? "" : ("" + jsk.storage)) + " tg=" + ((jsk === void) ? "" : ("" + jsk.target))); } catch(eS0) {}
						if(jsk !== void)
						{
							var sst = "" + jsk.storage;
							var sgt = "" + jsk.target;
							var sc = [sst, "main/" + sst, "sysscn/" + sst,
								"scenario/" + sst,
								"main/" + sst + ".ks", "sysscn/" + sst + ".ks",
								"scenario/" + sst + ".ks"];
							var si = 0;
							var shp = "";
							while(si < sc.count)
							{
								var sp = sc[si];
								var sx = 0;
								try { if(Storages.isExistentStorage(sp) == 1) sx = 1; }
								catch(eK3) { sx = 0; }
								if(sx == 1) { shp = sp; break; }
								si++;
							}
							if(shp != "")
							{
								try
								{
									__callDepth = 0;
									__callStackDic = %[];
									this.open(shp);
									__sysScriptJumps++;
									__sysjumpResolved = shp;
									if(sgt != "")
									{
										if(sgt.substring(0, 1) == "*")
											sgt = sgt.substring(1, sgt.length - 1);
										try { this.goToLabel(sgt); } catch(eK4) { try { Debug.message("[sj] goto err " + eK4.message); } catch(eS2) {} }
								try { Debug.message("[sj] open ok " + shp + " -> " + sgt); } catch(eS1) {}
									}
									return 0;
								}
								catch(eK5)
								{
									__sysjumpErrs++;
									__sysjumpErrMsg = "script:" + eK5.message;
									return 0;
								}
							}
						}
						// M4e：候选链按真实分布排 **sysscn → main → scenario**。
						// 只拼 scenario/ 是此前的真缺陷：真实 16 个页面里
						// 21 个文件在 sysscn、8 个在 main，scenario 下只有 5 个。
						var cands = ["sysscn/" + to + ".ks",
							"main/" + to + ".ks",
							"scenario/" + to + ".ks"];
						__sysjumpTried = "";
						var hitp = "";
						var ci = 0;
						while(ci < cands.count)
						{
							var cp = cands[ci];
							__sysjumpTried = (__sysjumpTried == "") ? cp
								: (__sysjumpTried + "|" + cp);
							var ex = 0;
							try { if(Storages.isExistentStorage(cp) == 1) ex = 1; }
							catch(e6) { ex = 0; }
							if(ex == 1) { hitp = cp; break; }
							ci++;
						}
						if(hitp == "")
						{
							__sysjumpErrs++;
							__sysjumpErrMsg = "not-found:" + to;
							return 0;
						}
						__sysjumpResolved = hitp;
						try
						{
							__callDepth = 0;
							__callStackDic = %[];
							this.open(hitp);
							// open() 只在读到非空文本时才算成功
							if(typeof __scText == "String" && __scText != "")
								__sysjumpLoads++;
							else { __sysjumpErrs++; __sysjumpErrMsg = "empty:" + to; }
						}
						catch(e)
						{
							__sysjumpErrs++;
							__sysjumpErrMsg = "" + e.message;
						}
						return 0;
					} incontextof ctx;
				// M4d：`[syshook name="…"]` = 调用游戏注册的系统钩子。
				// 真实 sysscn/title.ks 全篇只有 syshook/sysjump ——
				// title.init / title.start / title.logo / title.game 这些
				// 钩子里才是「画标题画面」的全部代码，空操作 = 黑屏。
				else if(nm == "syshook")
					h[nm] = function(elm) {
						__syshookCalls++;
						__compatNoops++;
						__compatLast = "syshook";
						var hn = (elm.name === void) ? "" : ("" + elm.name);
						__syshookLast = hn;
						if(hn != "")
							__syshookNames = (__syshookNames == "") ? hn
								: (__syshookNames + "," + hn);
						var hit = 0;
						try
						{
							// M68：先查 SystemHook.add 注册进来的表（游戏
							// main/custom.tjs 走这条），再退回 kag.sysHooks。
							var tbl = global.__sysHooks;
							if(typeof tbl == "Object" && tbl[hn] !== void) hit = 1;
						}
						catch(e4) { hit = 0; }
						if(hit == 0)
						{
							try
							{
								var tbl2 = kag.sysHooks;
								if(typeof tbl2 == "Object" && tbl2[hn] !== void) hit = 2;
							}
							catch(e4b) { hit = 0; }
						}
						if(hit == 0)
						{
							try
							{
								// M196：游戏侧 system.tjs 的真注册表是
								// SystemHook._map（我们的 global.SystemHook 被游戏
								// 脚本覆盖成 SystemManager/SystemRegistory 实例，add
								// 把 hook 塞进 _map）。标题页 title.logo/title.loop
								// 全在这张表里 —— 不查它 → 永远 miss → 标题菜单空白。
								var sh = global.SystemHook;
								if(typeof sh == "Object" && sh._map !== void
								   && sh._map[hn] !== void) hit = 3;
							}
							catch(e4c) { hit = 0; }
						}
						try {
							var xt = void;
							if(hit == 3) xt = global.SystemHook._map[hn];
							else if(hit == 1) xt = global.__sysHooks[hn];
							else if(hit == 2) xt = kag.sysHooks[hn];
							var xn = "?";
							try { xn = "" + (typeof xt); } catch(eXT) {}
							var xc = -1;
							try { xc = xt.count; } catch(eXC) {}
							Debug.message("SYSHOOK " + hn + " hit=" + hit + " t=" + xn + " count=" + xc);
						} catch(eSHL) {}
						if(hit != 0)
						{
							__syshookHits++;
							try
							{
								// M237：SystemHook 的 _map[名] 不是单个函数，而是
								// **按优先级排好的多个 hook 的容器**（实测
								// title.start count=2 / title.logo count=4）。
								// 以前把容器本身当函数调，等于一个 hook 都没执行，
								// 标题画面（全在 hook 里画）自然一片空白。
								var hv = void;
								if(hit == 1) hv = global.__sysHooks[hn];
								else if(hit == 2) hv = kag.sysHooks[hn];
								else if(hit == 3) hv = global.SystemHook._map[hn];
								var hc = 0;
								try { if(hv !== void && hv.count !== void) hc = +hv.count; } catch(eHC0) { hc = 0; }
								if(hc > 0)
								{
									try {
										var e0 = hv[0];
										var et = "?";
										try { et = "" + (typeof e0); } catch(eET) {}
										var ek = "?";
										try { ek = "" + e0; } catch(eEK) { ek = "<no-tostring>"; }
										if(ek.length > 60) ek = ek.substring(0, 60);
										Debug.message("SYSHOOK-EL " + hn + "[0] t=" + et + " v=" + ek);
									} catch(eEL) {}
									var hi = 0;
									while(hi < hc)
									{
										// M242：hook 体是**闭包**，调用时的 this 决定它看得见
										// 谁。以前 `hv[hi]()` 把 this 绑在 hook 容器（一个
										// Dictionary）上，hook 里所有 `this.xxx` / `kag.yyy`
										// 之外的成员访问全落空 —— 实测 4 个 title.logo、
										// 2 个 title.start hook 全部「调用成功但没有任何
										// 动作落地」，标题菜单一个按钮都不出。
										// 改成 incontextof kag：和游戏自己 SystemHook.call
										// 的上下文一致（hook 都是挂在 kag 的 window 上的）。
										// M295：`f incontextof o;` **只绑定上下文、不调用**。
										// 官方写法是 `(f incontextof this)();`（见 AnimationLayer.tjs:1024、
										// BGM.tjs:170）。少这对括号 = 整条 hook 一次都没执行过，而
										// try/catch 不报错 —— 表现是「命中数在涨、画面全无」。
										try { (hv[hi] incontextof kag)(); }
										catch(eH1)
										{
											__syshookErrs++;
											try { __syshookErrMsg = hn + "[" + hi + "]:" + eH1.message; }
											catch(eH1b) { __syshookErrMsg = "?"; }
											try { Debug.message("SYSHOOK-ERR " + __syshookErrMsg); } catch(eH1c) {}
										}
										hi++;
									}
								}
								else
								{
									// M295：同上 —— 单个 hook 也要带括号才真调用。
									(hv incontextof kag)();
								}
							}
							catch(e5)
							{
								__syshookErrs++;
								try { __syshookErrMsg = "" + e5.message; }
								catch(e5b) { __syshookErrMsg = "?"; }
								try { Debug.message("SYSHOOK-ERR " + hn + " : " + __syshookErrMsg); } catch(e5c) {}
							}
						}
						else if(hn != "")
						{
							// 未注册是**常态**（真实包里全是未注册），所以不计错误，
							// 只累计清单 —— 清单本身就是下一步要补的工作项。
							__syshookMiss++;
							// ⚠️ 空串在 TJS2 里是空指针字符串，取 .length 直接
							// SIGSEGV（REALPLAY 这一轮就是 exit code 139）。
							// 所以先判空、再谈长度 —— 顺序反了必崩。
							if(__syshookMissList == "")
								__syshookMissList = hn;
							else if(__syshookMissList.length < 512)
								__syshookMissList = __syshookMissList + "," + hn;
							// M4i：兜底渲染。真实标题页 100% 由 hook 画（标签本身
							// 不画图），145 个 hook 又全部没注册 —— 只记 miss 的话
							// 进了标题页就是一屏黑。真实资产里 logo/按钮是 pimg
							// （M4 才做），但**标题背景是普通 PNG**
							// `image/sys/title_bg_{cn,tw,en}.png`，我们能解。
							// 所以先按 hook 名兜一张背景，把「看得见」这一步拆出来做。
							// ⚠️ 这是兜底、不是官方语义：真版应由游戏侧
							// `SystemHook.add("title.logo", …)` 提供（见 main\custom.tjs）。
							var fbs = __syshookFallbackFor(hn);
							if(fbs != "") __applyFallback(fbs);
						}
						return 0;
					} incontextof ctx;
				// M4h：`[clearlayers]` 真清屏。真实 title.ks 一进来就调它 ——
				// 只记账的话 first 的背景会一直残留在标题页上。
				// 宿主侧的 GalBoxVisual.clear 就是清空场景图层，语义对得上
				// （KAG 的 page=fore/base 暂不区分，首屏只有一个 base 层）。
				else if(nm == "clearlayers")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "clearlayers";
						__clearCalls++;
						__titleTags = (__titleTags == "") ? "clearlayers"
							: (__titleTags + ",clearlayers");
						try { kag.mainConductor.__titleDirty = 1; } catch(eTd0) {}
						try
						{
							if(GalBoxVisual !== void) { GalBoxVisual.clear(); __clearOk++; }
						}
						catch(e8) { __clearErrMsg = "" + e8.message; }
						// M4i：清屏之后画面是空的。标题页的画全靠 145 个未注册的
						// hook，所以这里直接兜一张真实标题背景 —— 不赌 hook 被调，
						// 因为 idle pump 的拍数决定了能不能走到 title.logo。
						try
						{
							var cs = "" + this.curStorage;
							if(cs.indexOf("title") >= 0)
								__applyFallback("image/sys/title_bg_cn.png");
						}
						catch(e9) { __syshookFallbackErr = "" + e9.message; }
						return 0;
					} incontextof ctx;
				// M4y：`[sceneplay]` = 「进剧情」。宿主 loadScnScript 用 C++
				// ScnEngine 把 .scn 翻回一份 KAG 文本，落成 __scn_play.ks；这里
				// 再让 KAG **自己** open 它 —— 剧情仍然走同一条真 KAG 链路，
				// 而不是另起一套播放器（那会绕开已经验证过的对白/立绘/背景）。
				else if(nm == "sceneplay")
					h[nm] = function(elm) {
						__titleTags = (__titleTags == "") ? "sceneplay"
							: (__titleTags + ",sceneplay");
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						_scnBegin(st);
						return 0;
					} incontextof ctx;
				// M129d：`[next storage="001・アーサー王ver1.07.ks"]`。
				// 语义 = 「接下一本剧本」：把 storage 解析成真实文件后**直接开播**。
				// 解析链按真实包的实际布局排：
				//   ① scn/<storage>.scn        ← 真包主力（.ks 名对应 .ks.scn 字节码）
				//   ② scn/<storage>            ← storage 自带 .scn 尾巴时命中
				//   ③ <storage>.scn / <storage> ← 少数包直接平铺
				// target 只有在「不是本文件」时才有意义；真剧本这里是空的。
				else if(nm == "next")
					h[nm] = function(elm) {
						_nxtCalls++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						_nxtLog = (_nxtLog + ("" + elm.tagname) + "[" + st + "]");
						if(_nxtLog.length > 300)
							_nxtLog = _nxtLog.substring(_nxtLog.length - 300, 300);
						_nxtStorage = st;
						// `@next target=*after_mur eval="tf.afterstory==3"` ——
						// 真包里 next 的另一半语义：**条件跳本地标签**（等价于
						// `[jump target=*x cond=...]`，只是写法不同）。之前当成
						// 「无 storage 的错误」直接吞掉，六条 afterstory 分流全部失效。
						if(st == "")
						{
							var ltg = (elm.target === void) ? "" : ("" + elm.target);
							if(ltg != "" && ltg.substring(0, 1) == "*")
							{
								var lev = (elm.eval === void) ? "" : ("" + elm.eval);
								var lok = 1;
								if(lev != "")
								{
									try { lok = this.__scEvalExp(lev); } catch(eNV) { lok = 0; }
								}
								if(lok == 1)
								{
									var lhit = this.__scLabelPos(ltg.substring(1));
									if(typeof lhit == "Object")
									{
										__scPos = lhit["pos"];
										curLine = lhit["line"];
										_nxtOk++;
										return 1;
									}
									_nxtErrs++; _nxtErrMsg = "label:" + ltg;
									return 0;
								}
								_nxtErrs++; _nxtErrMsg = "skip:" + ltg;
								return 0;
							}
							_nxtErrs++; _nxtErrMsg = "no-storage";
							return 0;
						}
						var tgt = (elm.target === void) ? "" : "" + elm.target;
						_nxtTried = "";
						var hitp = _scnResolve(st);
						if(hitp == "")
						{
							_nxtErrs++;
							_nxtErrMsg = "not-found:" + st;
							return 0;
						}
						_nxtResolved = hitp;
						// 换本剧本：调用栈、连跳计数、循环保护都归零，
						// 否则上一本的 __repeatStreak 会把这本的头几次 jump 判成绕圈。
						__callDepth = 0;
						__callStackDic = %[];
						__repeatStreak = 0;
						__repeatTg = "";
						__loopGuarded = 0;
						curStorage = st;
						_histLines = 0;
						if(_scnBegin(hitp) == 1) { _nxtOk++; return 1; }
						_nxtErrs++;
						_nxtErrMsg = "play:" + _scnPlayErr;
						return 0;
					} incontextof ctx;
				// M129d：真包 .scn 段里的「时序/动画」类标签：先都收成 noop，
				// 只记账，不让它们把整段播死在行 2。
				else if(nm == "delayrun" || nm == "delaywait" || nm == "nowait2"
					|| nm == "waittrigger" || nm == "cancelwaittrigger"
					|| nm == "queuemotion" || nm == "waitmotion"
					|| nm == "stopmotion" || nm == "motionplay")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "scnTime";
						__scnTimeCalls++;
						return 0;
					} incontextof ctx;
				// M129d：`[set name='tf.start_storage' value='xxx']`。
				// KAG 的 set 是「给一个点路径赋值」，路径首段是全局对象（tf / f / sf…）。
				// 中间层不存在就现造一个字典，这样宏里先 set 后用的写法才成立。
				else if(nm == "set")
					h[nm] = function(elm) {
						var nmp = (elm.name === void) ? "" : "" + elm.name;
						if(nmp == "") return 0;
						var val = (elm.value === void) ? 0 : elm.value;
						var path = __fgSplitSep(nmp, ".");
						if(path.count == 0) return 0;
						var cur = void;
						try { cur = global[path[0]]; } catch(eG0) { cur = void; }
						if(typeof cur != "Object")
						{
							cur = %[];
							try { global[path[0]] = cur; } catch(eG1) { return 0; }
						}
						var pi = 1;
						while(pi < path.count - 1)
						{
							var seg = path[pi];
							var nx = void;
							try { nx = cur[seg]; } catch(eG2) { nx = void; }
							if(typeof nx != "Object")
							{
								nx = %[];
								try { cur[seg] = nx; } catch(eG3) { return 0; }
							}
							cur = nx;
							pi++;
						}
						var last = path[path.count - 1];
						try { cur[last] = val; } catch(eG4) { return 0; }
						__setCalls++;
						if(nmp == "tf.start_storage") __setTfStart = "" + val;
						return 0;
					} incontextof ctx;
				// `[eval delete tf.afterstory]` / `[eval exp="..."]`。
				// 只做两件真包用得到的事：delete 点路径、以及把表达式丢给 Scripts.eval。
				else if(nm == "eval")
					h[nm] = function(elm) {
						var ex = (elm.exp === void) ? "" : ("" + elm.exp);
						if(ex == "" && elm.__args !== void) ex = "" + elm.__args;
						if(ex == "") return 0;
						var e2 = ex;
						if(e2.substring(0, 7) == "delete ")
						{
							var dp = __fgSplitSep(e2.substring(7, e2.length - 7), ".");
							if(dp.count == 1) { try { delete global[dp[0]]; __setDel++; } catch(eD0) {} }
							else if(dp.count >= 2)
							{
								var ro = void;
								try { ro = global[dp[0]]; } catch(eD1) { ro = void; }
								if(typeof ro == "Object")
								{
									try { delete ro[dp[1]]; __setDel++; } catch(eD2) {}
								}
							}
							return 0;
						}
						try { Scripts.eval(e2); __setEval++; } catch(eE) { __setErr = "" + eE.message; }
						return 0;
					} incontextof ctx;
				// M129d：`[scenestart storage=… target=…]`（*envstart 段）。
				// 与 next 同一个语义，只是名字不同 —— KAGEX 里两条名字都在用。
				else if(nm == "scenestart")
					h[nm] = function(elm) {
						_nxtCalls++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						_nxtLog = (_nxtLog + ("" + elm.tagname) + "[" + st + "]");
						if(_nxtLog.length > 300)
							_nxtLog = _nxtLog.substring(_nxtLog.length - 300, 300);
						_nxtStorage = st;
						if(st == "") { _nxtErrs++; _nxtErrMsg = "ss:no-storage"; return 0; }
						if(_scnBegin(st) == 1) { _nxtOk++; return 1; }
						_nxtErrs++; _nxtErrMsg = "ss:" + _scnPlayErr;
						return 0;
					} incontextof ctx;
				// M260：真包 `scenario/start.ks` 的正文入口是**游戏自定义宏**
				// `[ゲーム開始 storage="001・アーサー王ver1.07.ks" target=""]`，
				// 宏体定义在 `scenario/macro.ks`（[eval][set][exit]）。
				// 我们的 parseKag 不做宏展开，这一行就成了「未知标签」被丢掉 ——
				// 实测 `start.ks` → 22 节点、14 标签、0 句正文，`_scnSegEnd`
				// 立刻变 1，正文永远不开始。
				// 这里把宏名直接当标签接住：解析出 storage 就和「新游戏」走同一条
				// `_scnBegin`（ScnEngine 解析 `scn/<name>.ks.scn`）。
				else if(nm == "ゲーム開始")
					h[nm] = function(elm) {
						_nxtCalls++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						_nxtLog = (_nxtLog + "ゲーム開始[" + st + "]");
						if(_nxtLog.length > 300)
							_nxtLog = _nxtLog.substring(_nxtLog.length - 300, 300);
						_nxtStorage = st;
						if(st == "") { _nxtErrs++; _nxtErrMsg = "gm:no-storage"; return 0; }
						// 宏体（scenario/macro.ks）实际做三件事：
						//   [eval delete tf.afterstory]
						//   [set name='tf.start_storage' value=%storage]
						//   [exit storage=%storage target="*jump"]
						// `start.ks` 的 `*jump` 段随后靠 `&tf.start_storage`
						// 调 `[next]`/`[scenestart]`。我们不展开宏，就必须把
						// 那句 `[set]` 的副作用补上，否则 &tf.start_storage
						// 一直是空 —— 实测正文入口就是这么被跳过的。
						try
						{
							if(typeof global.tf != "Object") global.tf = %[];
							global.tf.start_storage = st;
							global.tf.start_target = (elm.target === void) ? "" : "" + elm.target;
						}
						catch(eGT) {}
						if(_scnBegin(st) == 1) { _nxtOk++; return 1; }
						_nxtErrs++; _nxtErrMsg = "gm:" + _scnPlayErr;
						return 0;
					} incontextof ctx;
				// `[exit storage="start.ks" target="*gameend_title"]` ——
				// 宏「ゲーム開始」展开后的第一句，也是「进正文」的正门。
				else if(nm == "exit")
					h[nm] = function(elm) {
						_nxtCalls++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						_nxtLog = (_nxtLog + ("" + elm.tagname) + "[" + st + "]");
						if(_nxtLog.length > 300)
							_nxtLog = _nxtLog.substring(_nxtLog.length - 300, 300);
						var tgt = (elm.target === void) ? "" : "" + elm.target;
						if(st != "") _nxtStorage = st;
						// ⚠️ `[exit storage="start.ks" target="*jump"]` 里的 start.ks 是
						// **字面值**：宏「ゲーム開始」就是靠它「回到 start.ks 的 *jump
						// 段」，再由那段 `[next storage=&tf.start_storage]` 进正文。
						// 之前把它当「要去播这本剧本」直接 loadScnScript(start.ks)，
						// 于是 start.ks 被当成剧本重播一遍（真包表现为
						// `.ks parsed start.ks` + 16 段垃圾 + 永远进不了正文）。
						var same = 0;
						if(st == "" || st == curStorage) same = 1;
						else
						{
							try
							{
								var pa = Storages.getPlacedPath(st);
								var pb = Storages.getPlacedPath("" + curStorage);
								if(pa != "" && pa == pb) same = 1;
							}
							catch(eSQ) {}
						}
						if(same == 1)
						{
							if(tgt != "" && tgt.substring(0, 1) == "*")
							{
								var ehit = this.__scLabelPos(tgt.substring(1));
								if(typeof ehit == "Object")
								{
									__scPos = ehit["pos"];
									curLine = ehit["line"];
									_nxtOk++;
									return 1;
								}
								_nxtErrs++; _nxtErrMsg = "exit-label:" + tgt;
								return 0;
							}
							// 没有 target 就是「本剧本到此为止」
							__callDepth = 0;
							if(typeof __scText == "String" && __scStackLen == 0)
								__scPos = __scText.length;
							_nxtOk++;
							return 1;
						}
						// M260：正文态里 `[exit storage="001・アーサー王ver1.07.ks"]`
						// 是**换一本真剧本**（宏「ゲーム開始」的最后一句）。真包里
						// 这个名字对应的是编译后的 `scn/xxx.ks.scn`，不是文本，
						// 走 `__scPushCall` 只会把二进制当源码塞进文本栈 ——
						// 实测 start.ks 22 个节点一口气跑完、`_scnSegEnd=1`，
						// 正文永远不开始（seg 恒 1、白屏）。
						// 交给和「新游戏」同一条 `_scnBegin`（ScnEngine 解析 .scn）。
						if(_scnActive == 1)
						{
							var bok = 0;
							try { bok = _scnBegin(st); }
							catch(eXB) { _nxtErrMsg = "exit-begin:" + eXB.message; }
							if(bok == 1) { _nxtOk++; return 1; }
						}
						// 真的是**另一个文件**：切过去（不返回），再跳目标标签。
						if(this.__scPushCall(st) == 1) __callDepth--;
						if(tgt != "" && tgt.substring(0, 1) == "*")
						{
							var ehit2 = this.__scLabelPos(tgt.substring(1));
							if(typeof ehit2 == "Object") { __scPos = ehit2["pos"]; curLine = ehit2["line"]; }
						}
						_nxtOk++;
						return 1;
					} incontextof ctx;
				// M4g：真实 title.ks 用到、而我们没有的 5 个状态标签。
				// ⚠️ 每个名字必须**各自一个 handler**：`nm` 是外层 while 的
				// 局部变量，`incontextof ctx` 绑定后拿不到它 —— 真分发时
				// 直接撞 `Member "nm" does not exist`（REALTITLERUN 第一次就栽在这，
				// 而 M4f 只解析不分发，所以完全没暴露）。
				else if(nm == "sysinit")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "sysinit";
						__sysinitCalls++;
						__titleTags = (__titleTags == "") ? "sysinit"
							: (__titleTags + ",sysinit");
						return 0;
					} incontextof ctx;
				else if(nm == "syscurrent")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "syscurrent";
						__syscurrentCalls++;
						__titleTags = (__titleTags == "") ? "syscurrent"
							: (__titleTags + ",syscurrent");
						return 0;
					} incontextof ctx;
				else if(nm == "init")
					h[nm] = function(elm) {
						__compatNoops++;
						__compatLast = "init";
						__initCalls++;
						__titleTags = (__titleTags == "") ? "init"
							: (__titleTags + ",init");
						return 0;
					} incontextof ctx;
				else if(nm == "select")
					h[nm] = function(elm) {
						// M26：真选项菜单。参数由宿主从剧本原文切（[select "文字"
						// "*标签" ...]），这里按序号取、建层、等点击。
						__compatNoops++;
						__compatLast = "select";
						__selectCalls++;
						__titleTags = (__titleTags == "") ? "select"
							: (__titleTags + ",select");
						try
						{
							var cs = curStorage;
							if(typeof cs != "String") cs = "";
							if(cs == "") cs = "__scn_seg.ks";
							// 真 title.ks 第 40 行的 [select] 是「エキストラ」入口。
							// 它一停表整页就跑不完（M25 实测 REALTITLERUN 从
							// 11111111 掉到 1），所以标题场景只记账。
							var isTitle = (cs.indexOf("title") >= 0) ? 1 : 0;
							var g = GalBoxVisual.loadSelectArgs(cs);
							__selectGroups = g;
							// ⚠️ 别用 typeof 判数值：TJS2 的 typeof 对函数值都回
							// "Object"，对整数也不保证 "Number"。直接比大小。
							if(g <= 0) return 0;
							if(cs != _selStorage) { _selStorage = cs; _selOrd = 0; }
							var gi = _selOrd;
							_selOrd = _selOrd + 1;
							var n = GalBoxVisual.selectArgCount(cs, gi);
							__selectArgs = n;
							if(n < 2) return 0;
							var cnt = (n - (n % 2)) / 2;
							var texts = [];
							var tgts = [];
							var i = 0;
							while(i < cnt)
							{
								texts[i] = "" + GalBoxVisual.selectArg(cs, gi, i * 2);
								tgts[i] = "" + GalBoxVisual.selectArg(cs, gi, i * 2 + 1);
								i = i + 1;
							}
							_selTexts = texts;
							_selTargets = tgts;
							_selCount = cnt;
							_selFirst = texts[0];
							_selActive = 1;
							__selectMenus = __selectMenus + 1;
							// M35：快进到选项必须停 —— 选项是玩家的决定点，
							// 自动选一个等于替玩家做了选择。
							if(_fastOn == 1)
							{
								_fastOn = 0;
								try { global.__galboxAutoAdvance = 0; } catch(eFs) {}
							}
							// M38：自动也得停 —— 选项是玩家自己的决定。
							_autoOn = 0;
							if(isTitle == 0) _selectBuild(cnt);
							return 0;
						}
						catch(eSel) { __selectErrs = __selectErrs + 1; _selErr = "" + eSel.message; return 0; }
					} incontextof ctx;
				else if(nm == "linemode" || nm == "textwrite" || nm == "beginskip"
					|| nm == "skip" || nm == "endskip" || nm == "cancelskip"
					|| nm == "emb"
					|| nm == "call")
					h[nm] = function(elm) {
						// 语义上都是「模式开关 / 外部调用 / 钩子」：骨架不做
						// 真实现，但必须记一笔，判据才能证明这些标签真的被
						// 解析并消费过（而不是被 try 吞掉）。
						__compatNoops++;
						try { __compatLast = "" + nm; } catch(e2) { __compatLast = "?"; }
						return 0;
					} incontextof ctx;
				else if(nm == "se")
					h[nm] = function(elm) {
						__seCalls++;
						try
						{
							var buf = (elm.buf === void) ? 0 : +elm.buf;
							this.owner.se[buf].play(elm);
							// ⚠️ SE.play 在 loop=false 时会把 currentStorage 清成 ""（单发
							// 语义），所以**不能**拿它做「是否真的播了」的判据；这里直接
							// 记标签自己的 storage。
							__sePlaying = (elm.storage === void) ? "" : "" + elm.storage;
							try
							{
								GalBoxSound.play(__sePlaying,
									(elm.volume === void) ? -1 : +elm.volume, 0);
							} catch(eSound2) {}
						}
						catch(e) { __seErrs++; __seErrMsg = "" + e.message; }
						return 0;
					} incontextof ctx;
				else if(nm == "playvoice")
					h[nm] = function(elm) {
						_voiceCalls++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						if(st == "")
						{
							var buf = (elm.buf === void) ? 0 : +elm.buf;
							try { st = "" + this.owner.voice[buf].currentStorage; }
							catch(e0) { st = ""; }
						}
						if(st != "")
						{
							// M18：一句一条语音，上一条必须停掉，否则两句叠着放。
							if(_voicePlaying != "" && _voicePlaying != st)
							{
								try { GalBoxSound.stop(_voicePlaying); }
								catch(eV0) {}
								_voiceStops++;
							}
							_voicePlaying = st;
							try
							{
								GalBoxSound.play(st,
									(elm.volume === void) ? -1 : +elm.volume, 0);
							} catch(eV) {}
						}
						return 0;
					} incontextof ctx;
				else if(nm == "playbgm")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						if(st != "")
						{
							_bgmPlaying = st;
							try
							{
								GalBoxSound.play(st,
									(elm.volume === void) ? -1 : +elm.volume,
									(elm.loop === void) ? 1 : +elm.loop);
							} catch(eB) {}
						}
						return 0;
					} incontextof ctx;
				else if(nm == "playse")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						if(st != "")
						{
							try
							{
								GalBoxSound.play(st,
									(elm.volume === void) ? -1 : +elm.volume, 0);
							} catch(eS4) {}
						}
						return 0;
					} incontextof ctx;
				else if(nm == "stopse")
					h[nm] = function(elm) {
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						try { GalBoxSound.stop(st); } catch(eS5) {}
						return 0;
					} incontextof ctx;
						// M21：剧情进度存档 / 读档 —— 接到宿主的「storage + 节点光标」快照。
						else if(nm == "save")
							h[nm] = function(elm) {
								_saveCalls++;
								try { _saveRet = GalBoxVisual.saveScnProgress(); }
								catch(eSv) { _saveErr = "" + eSv.message; }
								return 0;
							} incontextof ctx;
						else if(nm == "load")
							h[nm] = function(elm) {
								_loadCalls++;
								try { _loadRet = GalBoxVisual.loadScnProgress(); }
								catch(eLd) { _loadErr = "" + eLd.message; }
								return 0;
							} incontextof ctx;
				else if(nm == "bgmvolume")
					h[nm] = function(elm) { return 0; } incontextof ctx;
				else if(nm == "stopvoice")
					h[nm] = function(elm) {
						_voiceStops++;
						var st = (elm.storage === void) ? "" : "" + elm.storage;
						try { GalBoxSound.stop(st); } catch(eV2) {}
						return 0;
					} incontextof ctx;
				else
					h[nm] = function(elm) { return 0; } incontextof ctx;
			}
			i++;
		}
	}
	// M2E61_END

	function getNextTag()
	{
		// M2E61T —— 与 M2E61 同生共死（负向对照按同标记删除）
		__installCompatTags();
		// M70：游戏自带系统层 main/custom.tjs —— 在这里加载，不放在宿主里。
		// 原因是 TJS2 的上下文：宿主在启动期直接 ExecScript 是在**顶层上下文**
		// 里跑的，那里 `kag` 是 undefined（实测 typeof kag == "undefined"），
		// 而真包 custom.tjs 里满是 Dialog.add / SystemHook.add / kag.xxx，
		// 一进去就抛。这里由解析器自己触发，Scripts.execStorage 继承的是
		// conductor 的上下文，kag 可见，和真包里「游戏自己的 system 脚本
		// 去 exec 它」是同一层。
		// 失败不致命：它用到的原生面远比我们实现的多。
		if(__gameSystemLoaded == 0)
		{
			__gameSystemLoaded = 1;
			try
			{
				if(Storages.isExistentStorage("main/custom.tjs"))
				{
					__gameSystemTried = 1;
					Scripts.execStorage("main/custom.tjs");
					__gameSystemOk = 1;
				}
				else __gameSystemTried = 0;
			}
			catch(eGS)
			{
				try { __gameSystemErr = "" + eGS.message; } catch(eGS2) {}
			}
		}
		// M2E59T_BEGIN
		if(__scText !== void)
		{
			__nextCalls++;
			var tg = __scNextTag();
			if(tg !== void)
			{
				if(__tagCount == 0) __firstTag = tg.tagname;
				__tagCount++;
			}
			return tg;
		}
		// M2E59T_END
		// M2E44_BEGIN —— NOTAG44 负向对照按此标记整段删除
		// one-shot 分支：把 gp44Left 从 0 翻到 1，返回最小 tag 字典。
		// tagname 选官方 handlers 字典里真实注册的 "clickskip"（MainWindow
		// getHandlers() 有 `clickskip : function(elm)`），其 handler 只读
		// elm.enabled、写 MainWindow 已声明的 clickSkipEnabled、返回 0 ——
		// 是官方 handler 表里最浅的一条，专门用来打通 onTag 分发链路本身。
		// 返回 0 ⇒ 官方走 `step == 0` 分支 `timer.interval = 0; continue;`
		// ⇒ 第二次 getNextTag() 落到下面的 return void; ⇒ 干净收尾。
		if(gp44Left == 0)
		{
			gp44Left = 1;
			return %["tagname" => "clickskip", "enabled" => 1];
		}
		// M2E44_END
		// M2E45_BEGIN —— NOTAG45 负向对照按此标记整段删除
		// M2e-45：队列第二发 —— 官方 ch tag（文字表示）。官方 MessageLayer.
		// processCh(ch) 会走布局计算后调 lineLayer.drawText(...)，而 GalBox
		// Layer 骨架（M2e-2 起）没有 drawText —— 静态推演的本轮实测停点。
		// text 给 ASCII "A"：字面内容不参与任何比较，避开编码变量。
		// ch handler 前置状态全部已声明：updateBeforeCh=0（跳过 -5 事件分支）、
		// currentWithBack=false（跳过 comp 行）、autoWCEnabled=false（跳过
		// 自动等待）、current=fore.messages[0]（MainWindow 构造器 371 行）。
		// M2E58_BEGIN —— NOSCENARIOGUARD 负向对照按此标记整段删除
		// 只有「主场景 Conductor」才继续发 ch / l。AnimationConductor（行末
		// glyph 等动画用的 Conductor）也继承本骨架，会把同一个队列当成自己的
		// 剧本，于是 onTag 派发到 AnimationLayer.tjs:288 的
		// `owner[obj.tagname]` —— 在 Layer 派生实例上不存在 `ch`，就是 run
		// 46344775880 的停点 `Member "ch" does not exist`（fatal 里 file 为空、
		// 行 1，正是没有 scenario 可报的动画 Conductor 指纹）。
		// clickskip 段保留给所有 Conductor（M2e-56 的 owner["clickskip"] 缺口
		// 就是靠动画 Conductor 发一拍 clickskip 才验得出来的），ch 之后只给主场景。
		if(!__isScenarioConductor()) return void;
		// M2E58_END
		if(gp45Left == 0)
		{
			gp45Left = 1;
			return %["tagname" => "ch", "text" => "A"];
		}
		// M2E45_END
		// M2E49_BEGIN —— NOTAG49 负向对照按此标记整段删除
		// M2e-49：队列第三发 —— 官方 l tag（行末点击等待）。官方 handler 走
		// showLineBreak（MainWindow.tjs:4080）：elm.canskip 缺省 void ⇒ 短路
		// 进 -4 短返回，或走行末 glyph + conductor.wait(click) ⇒ -2 —— 两条
		// 出口都干净，lastTagName 停在 "l"。字段最小化：只带 tagname。
		// （前提：泵升级为有界多拍 —— step>0 的 acs 等待后单拍泵够不到 l。）
		if(gp49Left == 0)
		{
			gp49Left = 1;
			return %["tagname" => "l"];
		}
		// M2E49_END
		return void;
	}
	// M2E43_END

	// M2E44_BEGIN —— NOTAG44 负向对照按此标记整段删除
	// gp44Left：getNextTag() 的 one-shot 状态槽位。0 = 还没发过标签；
	// 1 = 已发过，之后恒走 void 收尾。放成实例成员而不是局部变量，
	// 是因为 getNextTag() 是无参方法，状态必须挂在 this 上；每个
	// Conductor 实例（mainConductor / extraConductor）各有一份，
	// 互不串扰。
	//
	// 为什么是「固定发一条 clickskip」而不是真解析 first.ks：真解析需要
	// Storages.readFile（宿主还没注册这个原生方法，TJS2 侧读不到文件
	// 内容），那是实现层工作（交接文档方向 A 的范围）。M2e-44 的目标是
	// 用最小改动让官方 onTag 分发链路首次真执行，并把「分发跑过没有」
	// 变成 A 判据可断言的硬指标（probe 444）。链路打通后，后续里程碑
	// 换更深的 tag（wait / s / ch / bg）或补 readFile 就能继续按停点推进。
	var gp44Left = 0;
	// M2E44_END

	// M2E45_BEGIN —— NOTAG45 负向对照按此标记整段删除
	// gp45Left：队列第二发（ch tag）的 one-shot 状态槽位，语义同 gp44Left：
	// 0 = 还没发过，1 = 已发过。与 gp44Left 分开声明（而不是合成一个计数
	// 槽位）是为了让 NOTAG45 负向对照能**只删 ch 那一段**、保留 M2e-44 的
	// clickskip 路径 —— 变量唯一性纪律。
	var gp45Left = 0;
	// M2E45_END

	// M2E49_BEGIN —— NOTAG49 负向对照按此标记整段删除
	// gp49Left：队列第三发（l tag）的 one-shot 状态槽位，语义同 gp44Left /
	// gp45Left：0 = 还没发过，1 = 已发过。独立声明让 NOTAG49 能只删 l 段、
	// 保留 M2e-44/45 的 clickskip/ch 路径（变量唯一性纪律）。
	var gp49Left = 0;
	// M2E49_END

	// M2E54_BEGIN —— NOCLEARSTACK 负向对照按此标记整段删除
	// 官方 KAGParser 原生类的 clearCallStack()：清空调用栈（subroutine
	// call/return 栈）。M2e-53 修复后泵驱动的 l 路径走到
	// AnimationLayer.loadImages 尾部：elm.storage="linebreak" 有同名
	// .asd 动画信息文件（官方包内 LineBreak.asd）⇒ loadAnimInfo(0,'') ⇒
	// seg.clearCallStack()（AnimationLayer.tjs:431，seg 是
	// AnimationConductor extends Conductor extends KAGParser）⇒ run
	// 44899892227 的实测停点 `Member "clearCallStack" does not exist`。
	// 骨架无调用栈可清，空实现即可；返回值官方为 void。
	// M262：读一次 `scn/scenelist.scn`（整本剧情的场景表）。
	function _scnFlowLoad()
	{
		if(_flowOk == 1) return 1;
		_flowCalls++;
		try
		{
			var l = GalBoxVisual.scnFlow();
			if(typeof l != "Object") { _flowOk = 0; _flowErr = "ret:" + l; return 0; }
			_flowList = l;
			_flowOk = 1;
			return 1;
		}
		catch(eFL) { _flowOk = 0; _flowErr = "" + eFL.message; }
		return 0;
	}

	// 当前 .scn 播完后，按 scenelist 找**下一本剧本**并开播。
	// 同一个 storage 的多个 chunk（*com_part_1 → *dummy1 …）我们本来就
	// 按文件顺序连续播完了，所以这里只挑「storage 变了」的那一条，避免
	// 把同一段剧情反复重播。
	function _scnFlowNext()
	{
		if(_scnFlowLoad() != 1) return 0;
		var i = _flowIdx + 1;
		while(i < _flowList.count)
		{
			var e = _flowList[i];
			var st = (e.storage === void) ? "" : "" + e.storage;
			if(st != "" && st != _flowCurStorage)
			{
				_flowIdx = i;
				_flowCurStorage = st;
				_flowAdv++;
				if(_scnBegin(st) == 1) return 1;
				// 这一本打不开就继续找下一本，别把剧情卡死。
			}
			i++;
		}
		return 0;
	}

	// M281：读档后把「当前播到哪一本」对齐到存档那本，之后播完才接得上下一本。
	function _scnFlowSeek(st)
	{
		_flowCurStorage = st;
		if(_scnFlowLoad() != 1) return 0;
		var i2 = 0;
		while(i2 < _flowList.count)
		{
			var e2 = _flowList[i2];
			var s2 = (e2.storage === void) ? "" : "" + e2.storage;
			if(s2 == st) { _flowIdx = i2; return 1; }
			i2 = i2 + 1;
		}
		return 0;
	}

	// M14：喂一句。返回宿主写出的字节数：>0 = 有下一句；0 = 剧本播完；-1 = 失败。
	function _scnSegPlay()
	{
		if(_scnActive != 1) return 0;
		// M41：快进只跳过读过的部分。原版 Ctrl 遇到新剧情会自己停 ——
		// 否则一路按下去整本剧本就被吞了，玩家根本不知道自己错过了什么。
		if(_fastOn == 1)
		{
			var nu = -1;
			try { nu = GalBoxVisual.nextUnreadNode(); }
			catch(eNU) { _scnSegErr = "nu:" + eNU.message; nu = -1; }
			if(nu >= 0)
			{
				_fastOn = 0;
				_fastStopped++;
				try { global.__galboxAutoAdvance = 0; } catch(eNU2) {}
				return 0;
			}
		}
		var n = -1;
		try { n = GalBoxVisual.loadScnScriptSeg(1); }
		catch(eSeg) { _scnSegErr = "" + eSeg.message; return -1; }
		if(n > 0)
		{
			_scnSegCalls++;
			if(_fastOn != 1)
			{
				try { GalBoxVisual.markVisitedTo(GalBoxVisual.scnSegCursor()); }
				catch(eMK) {}
			}
			try { kag.process("__scn_seg.ks"); }
			catch(eSeg2) { _scnSegErr = "" + eSeg2.message; return -1; }
		}
		else if(n == 0)
		{
			// M262：一本播完不是「剧情结束」，而是「该去 scenelist 的下一本」。
			if(_scnFlowNext() != 1) _scnSegEnd = 1;
			else return 1;
		}
		return n;
	}

	function clearCallStack()
	{
	}
	// M2E54_END
}
)GALBOXSHIM";

static const char kShimSrc8[] = R"GALBOXSHIM(// GalBoxAsyncTrigger.tjs — GalBox 自写的 `AsyncTrigger` 骨架（**非官方**，Milestone 2e-12）
//
// 官方 `AsyncTrigger` 是 kirikiri2 核心里的原生类（AsyncTriggerIntf.cpp，
// 把回调投递到主线程/空闲时执行的触发器）。run 44052678080（M2e-11）
// 实测的下一缺口正是 BaseConductor 构造里的：
//     Member "AsyncTrigger" does not exist @ Conductor.tjs:33
//     (oneshot = new AsyncTrigger(timerCallback, ''))
//
// 逐条统计官方 20 个系统脚本对 AsyncTrigger 的用法（5 处构造），只有：
//   new AsyncTrigger(callback, name)
//   .cached（写，事件缓存开关）/ .mode（写，atm* 模式，常量已在官方表）
//   .trigger()（触发回调）/ .cancel()（取消）
//   invalidate <obj>（走 finalize）
// 官方注释写明第二参数空字符串表示直接调用第一参数的回调函数，不走消息泵。
//
// 骨架只存回调与属性、trigger() 立刻同步调用回调（因为没有主线程事件泵，
// 立即执行是最接近「cached 投递」语义的可运行近似）；不排队、不空闲调度。
//
// ⚠️ TJS2 语法雷（M2e-3 踩过）：方法定义不要用 `...` 变参；`invalidate`
// 是对象关键字不能当函数名 —— finalize 由 TJS2 invalidate 自动触发。

class AsyncTrigger
{
	var callback;
	var name = "";
	var cached = false;
	var mode = 0; // atmNormal；官方 atm* 常量见 GalBoxConsts.tjs

	function AsyncTrigger(cb, nm)
	{
		callback = cb;
		name = nm;
	}

	function finalize() {}

	function trigger()
	{
		// 没有事件泵，同步调用回调（第二参数为空串时官方本就直接调用）。
		if (callback !== void) callback();
	}

	function cancel() {}
}
)GALBOXSHIM";

static const char kShimSrc9[] = R"GALBOXSHIM(// GalBoxSound.tjs — GalBox 自写的 `MIDISoundBuffer` 骨架（**非官方**，Milestone 2e-25）
//
// 官方 `MIDISoundBuffer` 是 kirikiri2/src/core/sound/MidiSoundBuffer.cpp 里的
// **原生类**（绑死 Windows MIDI API）。KAG 的音频脚本 `BGM.tjs` 第 114 行：
//
//   class KAGMIDISoundBuffer extends MIDISoundBuffer, KAGSoundBuffer
//
// 没有 MIDISoundBuffer，BGM.tjs 的类定义链就断在这 —— M2e-24 补上
// cursorX/cursorY 后，run 44216212216 实测的阻塞点正是
// `Member "MIDISoundBuffer" does not exist` @ BGM.tjs:114。
// 这是启动链**首次跳出 Layer/Window 视觉领域**，进入音频类领域。
//
// 与 GalBoxWindow.tjs 同理：这是**过渡骨架**，只让类名可解析（global 上有
// 类对象）、基类构造可调用，把下一批缺口（fade / stop / status / midiOut 等
// 成员，见 BGM.tjs:65/74/77/87/287 对 sbclass 的调用）逼出来。
// 它**不发声、不碰 MIDI 设备**。WaveSoundBuffer / CDDASoundBuffer 同族类
// 等 BGM/SE 执行路径实测需要时再补（一个里程碑跨一个停点）。

// M2E25_BEGIN —— NOMIDI 负向对照按**文件级**删除（同 M2e-7/11/12 模式）：
// 整个 GalBoxSound.tjs 不放进夹具，必须复现 MIDISoundBuffer@BGM.tjs:114。
class MIDISoundBuffer
{
	var owner;
	// M2E29A_BEGIN —— NOPAUSED 负向对照按此标记整段删除
	// 官方 SoundBufferIntf 的**暂停位** paused（bool）。真实使用点在
	// BGM.tjs:585 `dic.paused = buf1.paused;`（store() 存状态）与
	// BGM.tjs:309 `buf.paused = paused;`（playBuffer）—— 注意这是对
	// **类实例**的属性访问，缺了就抛 MemberNotFound（与 M2e-28 发现的
	// `this.xxx` 代理返回 void 不同）、链路真实停止。
	var paused = false;
	// M2E29A_END
	// M2E66_BEGIN —— MIDI 缓冲的收尾面
	// `BGM.changeDevice("Wave")` 先 freeBuffers()（`invalidate buf1`），
	// 而 invalidate 要求对象上有 finalize —— MIDI 骨架缺它时实测报
	// `Member "finalize" does not exist`，切设备整条失败。
	// GalBox 只支持 Wave；这里补齐收尾/停止面，让切设备这条路能走完。
	var __storage = "";
	var __playing = "";
	var __loop = false;
	var __volume = 0;
	var __samplePos = 0;
	property looping
	{
		getter { return __loop; }
		setter(v) { __loop = v ? true : false; }
	}
	property volume
	{
		getter { return __volume; }
		setter(v) { __volume = v; }
	}
	property samplePosition
	{
		getter { return __samplePos; }
		setter(v) { __samplePos = v; }
	}
	function open(storage) { __storage = (storage === void) ? "" : "" + storage; return 1; }
	function play() { __playing = __storage; }
	function stop() { __playing = ""; }
	function stopFade() {}
	function finalize() {}
	// M2E66_END

	function MIDISoundBuffer(o)
	{
		owner = o;
	}
}
// M2E25_END

// M2E26_BEGIN —— NOWAVE 负向对照按此标记整段删除
// 官方 WaveSoundBuffer 是 kirikiri2/src/core/sound/WaveSoundBuffer.cpp 里的
// 原生类（WAV/OGG 解码 + 播放，绑死 Windows 音频 API）。两处用名：
//   SE.tjs:4   `class SESoundBuffer extends WaveSoundBuffer`（效果音基类）
//   BGM.tjs:95 `class KAGWaveSoundBuffer extends WaveSoundBuffer, KAGSoundBuffer`
//   SE.tjs:19  `super.WaveSoundBuffer(owner);`（super 链调基类构造）
// M2e-25 补上 MIDISoundBuffer 后启动链停在 SE.tjs:4。
//
// 同 MIDISoundBuffer：过渡骨架，只让类名可解析 + 构造可调；
// play / stop / status / volume / fade 等成员等实测停点再补。
class WaveSoundBuffer
{
	var owner;
	// M2E30_BEGIN —— NOPAN 负向对照按此标记整段删除
	// 官方 SE.tjs:213-223 定义了 `property pan`（setter 写 super.pan = x*1000，
	// getter 读 super.pan \ 1000）—— 即**基类** WaveSoundBuffer 上要有 pan，
	// 单位 1/1000（-1000 左 / 0 中 / 1000 右）。A 场景实测停点：
	// `Member "pan" does not exist @ SE.tjs:221`。
	//
	// ⚠️ 必须用 **property** 而不是 var（run 44319521519 实测）：
	// 光写 `var pan = 0;` 时 `super.pan` 仍然解析不到（本引擎的 super 代理
	// 只走类对象上的访问器/方法，不暴露实例字段），A 照样停在 221。
	// 改成 var 存储 + property 访问器后 super 链才能读到。
	// 只给 Wave 一份：MIDI 侧目前无证据（BGM 用 audioBalance），等实测再补。
	var panValue = 0;
	property pan
	{
		getter { return panValue; }
		setter(v) { panValue = v; }
	}
	// M2E30_END
	// M2E29B_BEGIN —— NOPAUSED 负向对照按此标记整段删除
	// 同 MIDISoundBuffer：Wave 缓冲区也有 paused（BGM.tjs:393/400
	// `buf1.paused = true/false;` 在 pause/resume 路径上）。
	var paused = false;
	// M2E29B_END
	// M2E65_BEGIN —— BGM/SE 生命周期面
	// 官方 BGM.playBuffer（BGM.tjs:233）与 SE.play（SE.tjs:31）会对缓冲区调
	// open(storage) / play() / stop() / looping / volume / paused / labels /
	// samplePosition / stopFade；缺一个就在 try 里被吞成
	// `BGM の停止に失敗しました : Member "stop" does not exist`（本地实测）。
	// 骨架不真出声（音频后端留给后续接入），但必须把**状态**收下来：
	// playingStorage 让上层能断言「这条 bgm/se 真的走到了播放」。
	var __storage = "";
	var __playing = "";
	var __openCalls = 0;
	var __playCalls = 0;
	var __stopCalls = 0;
	var __loop = false;
	var __volume = 0;
	var __samplePos = 0;
	var labels = %[];
	// M98: 官方 WaveSoundBuffer.status —— BGM.tjs:88 读 sbclass.status 做状态机。
	// 我们不真出声，但状态必须对：没打开就 stop，打开且播放中就 play。
	property status
	{
		getter
		{
			if (__playing == "") return "stop";
			return paused ? "pause" : "play";
		}
	}

	property playingStorage
	{
		getter { return __playing; }
	}
	property looping
	{
		getter { return __loop; }
		setter(v) { __loop = v ? true : false; }
	}
	property volume
	{
		getter { return __volume; }
		setter(v) { __volume = v; }
	}
	property samplePosition
	{
		getter { return __samplePos; }
		setter(v) { __samplePos = v; }
	}
	property storageName
	{
		getter { return __storage; }
	}
	function open(storage)
	{
		__storage = (storage === void) ? "" : "" + storage;
		__openCalls++;
		return 1;
	}
	// M12：出声。官方 SE.tjs/BGM.tjs 都是 open(storage) → play()，所以把
	// GalBoxSound.play 挂在 play() 上就够：宿主按 storage 前缀分到 playse /
	// playbgm / playvoice，平台侧进的是 KAG 那条链同一个混音器。
	// 平台没有音频层时（Linux 自测）宿主只记数，不抛。
	function play()
	{
		__playing = __storage;
		__playCalls++;
		try { GalBoxSound.play(__storage, __volume, __loop ? 1 : 0); } catch(e) {}
	}
	function stop()
	{
		__playing = "";
		__stopCalls++;
		try { GalBoxSound.stop(__storage); } catch(e) {}
	}
	function stopFade() {}
	function fade(to, time, wait = true) { __volume = to; }
	function onFadeCompleted() {}
	function onStatusChanged() {}
	function finalize() {}
	// M2E65_END

	function WaveSoundBuffer(o)
	{
		owner = o;
	}
}
// M2E26_END

// PhaseVocoder —— Kirikiri 的变速变调处理器（原生插件 audio）。
// 真包 WaveSoundBuffer 构造里 `new PhaseVocoder()` 拿它做语音变速，
// 我们不处理音频，给个能 new、能 process 的空壳即可，避免构造链断掉。
class PhaseVocoder
{
	var pitch = 1.0;
	var frequency = 1.0;
	var speed = 1.0;
	var fillMode = 0;
	var windowSize = 1024;
	var overSampling = 24;
	function PhaseVocoder() {}
	function process(dest, src, start, count) { return 0; }
	function clear() {}
	function setPitch(v) { pitch = v; return 0; }
	function setFrequency(v) { frequency = v; return 0; }
	function setSpeed(v) { speed = v; return 0; }
}
)GALBOXSHIM";

static const char kShimSrc10[] = R"GALBOXSHIM(// GalBoxMovie.tjs — GalBox 自写的 `VideoOverlay` 骨架（**非官方**，Milestone 2e-27）
//
// 官方 `VideoOverlay` 是 kirikiri2/src/core/visual/VideoOverlay.cpp 里的
// **原生类**（Windows 上走 DirectShow / WMV，绑死 tp_stub）。KAG 的影片脚本
// `Movie.tjs` 第 4 行就是 `class Movie extends VideoOverlay`，第 16 行
// `super.VideoOverlay(...)` 用 super 链调基类构造。
//
// M2e-26 补上 WaveSoundBuffer 后，run 44298320673 实测的阻塞点正是
// `Member "VideoOverlay" does not exist` @ Movie.tjs:4。
// 这是音频领域之后紧接着的**影片播放领域**（Movie.tjs 另带播放/停止/
// 状态查询/层叠加等大面）。
//
// 与 GalBoxSound.tjs 同理：**过渡骨架**，只让类名可解析、基类构造可调用。
// Movie.tjs 里大量成员（mode / visible / loop / frame / numberOfAudioStream /
// audioBalance / audioVolume / enabledAudioStream / segmentLoopFrame /
// playRate / open / play / stop / status …）等执行路径实测逼出来再补，
// 不预置猜测性实现。

// M2E27_BEGIN —— NOVIDEO 负向对照按**文件级**删除（同 M2e-25 模式）：
// 整个 GalBoxMovie.tjs 不放进夹具，必须复现 VideoOverlay@Movie.tjs:4。
class VideoOverlay
{
	var owner;
	// M2E31_BEGIN —— NOMODE 负向对照按此标记整段删除
	// 官方 VideoOverlay 的**播放模式** mode（vomOverlay=0 / vomLayer=1 / vomMixer=2，
	// 常量表 GalBoxConsts.tjs:42 已逐字提供）。A 场景实测停点：
	// `Member "mode" does not exist @ Movie.tjs:30`（store() 里 `dic.mode = mode;`）。
	// 全库 mode 读写都在 Movie.tjs（30/31/62/64/181/193/269/273）⇒ 普通实例成员，
	// 无 super 访问 ⇒ var 即可（对比 M2e-30 的 pan 必须 property）。
	// 初值取 vomLayer(1)：Movie 默认把影片画在图层上，overlay 是显式选项。
	var mode = vomLayer;
	// M2E31_END
	// M2E33_BEGIN —— NOVISIBLE 负向对照按此标记整段删除
	// 官方 VideoOverlay 的可见性标志 visible（影片图层是否显示，true/false）。
	// A 场景实测停点：`Member "visible" does not exist @ Movie.tjs:33`
	// （store() 里 `dic.visible = visible;`，253 行 restore() 里再写回）。
	// 官方脚本全是裸标识符读写（无 this./super.）⇒ 普通实例成员 ⇒ var 即可
	// （对比 M2e-30 的 pan 必须 property）。初值 true：图层默认可见。
	var visible = true;
	// M2E33_END
	// M2E34_BEGIN —— NOLOOP 负向对照按此标记整段删除
	// 官方 VideoOverlay 的循环播放标志 loop（true=循环，false=播完停）。
	// A 场景实测停点：`Member "loop" does not exist @ Movie.tjs:34`
	// （store() 里 `dic.loop = loop;`，65 行 restore() 写回 `loop = dic.loop;`，
	// 264 行 restore 再读 xml）。裸标识符读写、无 super ⇒ 普通实例成员 ⇒ var。
	// 初值 false：默认播完即停。
	var loop = false;
	// M2E34_END
	// M2E35_BEGIN —— NOFRAME 负向对照按此标记整段删除
	// 官方 VideoOverlay 的当前播放帧号 frame（帧单位）。
	// A 场景实测停点：`Member "frame" does not exist @ Movie.tjs:35`
	// （store() 里 `dic.frame = frame;`，89 行 `frame = dic.frame;`、265 行
	// restore 再读）。裸标识符读写、无 super ⇒ 普通实例成员 ⇒ var。
	// 初值 0：88 行 `if(dic.frame >= 0)` 表示负值才是「不设置帧」。
	var frame = 0;
	// M2E35_END
	// M2E36_BEGIN —— NOAUDIOSTREAM 负向对照按此标记整段删除
	// 官方 VideoOverlay 的音频流数量 numberOfAudioStream（store() 37 行与
	// restore() 91 行都只做 `if(numberOfAudioStream > 0)` 判断）。裸标识符读、
	// 无 super ⇒ 普通实例成员 ⇒ var。初值 0：默认无音频流，天然跳过 38-40 行
	// 的 audioBalance/audioVolume/enabledAudioStream（那几个等实测逼出来再补）。
	var numberOfAudioStream = 0;
	// M2E36_END
	// M2E37_BEGIN —— NOSEGSTART 负向对照按此标记整段删除
	// 官方 VideoOverlay 的分段循环起始帧 segmentLoopStartFrame（store() 44 行
	// 存，99 行 super.setSegmentLoop(dic.segmentLoopStartFrame, ...) 读回）。
	// 裸标识符读、无 super 访问自身 ⇒ 普通实例成员 ⇒ var。初值 0。
	var segmentLoopStartFrame = 0;
	// M2E37_END
	// M2E38_BEGIN —— NOSEGEND 负向对照按此标记整段删除
	// 官方 VideoOverlay 的分段循环结束帧 segmentLoopEndFrame（store() 45 行
	// 存，99 行 super.setSegmentLoop(start, end) 读回）。裸标识符读、无 super
	// ⇒ 普通实例成员 ⇒ var。初值 0（与 startFrame 对称）。
	var segmentLoopEndFrame = 0;
	// M2E38_END
	// M2E39_BEGIN —— NOPERIOD 负向对照按此标记整段删除
	// 官方 VideoOverlay 的周期事件帧 periodEventFrame（store() 46 行存，
	// restore() 87 行 `periodEventFrame = dic.periodEventFrame` 回写；注释要求
	// 此设定必须在 frame 之前）。裸标识符读、无 super ⇒ 普通实例成员 ⇒ var。
	// 初值 0（与 frame 对称，负值是「不设置」的哨兵）。
	var periodEventFrame = 0;
	// M2E39_END
	function VideoOverlay(o = void)
	{
		owner = o;
	}

	// M102：真包 Movie.tjs 的 calcAspectZoom() 用 setBounds(l,t,w,h) 摆影片层，
	// 另有 setPos/setSize/open/play/stop 等一整套原生接口。iOS 侧暂时不出影，
	// 但方法必须存在（否则 Initialize 在 Movie.tjs 就断了）。
	var left = 0;
	var top = 0;
	var width = 0;
	var height = 0;
	var originalWidth = 0;
	var originalHeight = 0;
	var status = "stop";
	function setBounds(l, t, w, h) { left = l; top = t; width = w; height = h; }
	function setPos(l, t) { left = l; top = t; }
	function setSize(w, h) { width = w; height = h; }
	function open(storage) { status = "open"; return 1; }
	function play() { status = "play"; return 1; }
	function stop() { status = "stop"; return 1; }
	function pause() { status = "pause"; return 1; }
	function close() { status = "stop"; return 1; }
	function selectAudioStream(i) { return 0; }
	function setSegmentLoop(s, e) { segmentLoopStartFrame = s; segmentLoopEndFrame = e; }
}
// M2E27_END
)GALBOXSHIM";

static const GalBoxShimSource kShims[] = {
    {"system/GalBoxConsts.tjs", "M2E4_OFFICIAL_CONSTS", kShimSrc0, (unsigned int)(sizeof(kShimSrc0) - 1)},
    {"system/GalBoxFont.tjs", "M2E10_FONT_SKELETON", kShimSrc1, (unsigned int)(sizeof(kShimSrc1) - 1)},
    {"system/GalBoxLayer.tjs", "M2E2_LAYER_SKELETON", kShimSrc2, (unsigned int)(sizeof(kShimSrc2) - 1)},
    {"system/GalBoxWindow.tjs", "M2E3_WINDOW_SKELETON", kShimSrc3, (unsigned int)(sizeof(kShimSrc3) - 1)},
    {"system/GalBoxPad.tjs", "M2E6_PAD_SKELETON", kShimSrc4, (unsigned int)(sizeof(kShimSrc4) - 1)},
    {"system/GalBoxMenu.tjs", "M2E7_MENU_SKELETON", kShimSrc5, (unsigned int)(sizeof(kShimSrc5) - 1)},
    {"system/GalBoxTimer.tjs", "M2E9_TIMER_SKELETON", kShimSrc6, (unsigned int)(sizeof(kShimSrc6) - 1)},
    {"system/GalBoxKAGParser.tjs", "M2E11_KAGPARSER_SKELETON", kShimSrc7, (unsigned int)(sizeof(kShimSrc7) - 1)},
    {"system/GalBoxAsyncTrigger.tjs", "M2E12_ASYNCTRIGGER_SKELETON", kShimSrc8, (unsigned int)(sizeof(kShimSrc8) - 1)},
    {"system/GalBoxSound.tjs", "M2E25_SOUND_SKELETON", kShimSrc9, (unsigned int)(sizeof(kShimSrc9) - 1)},
    {"system/GalBoxMovie.tjs", "M2E27_MOVIE_SKELETON", kShimSrc10, (unsigned int)(sizeof(kShimSrc10) - 1)},
};

const GalBoxShimSource *GalBoxShims() { return kShims; }
int GalBoxShimCount() { return (int)(sizeof(kShims) / sizeof(kShims[0])); }

} // namespace host
} // namespace galbox
