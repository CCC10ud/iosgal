# GalBox 原生 · 项目复验手册

> 交给接手复验的 agent：照第 4–6 节跑一遍，就能独立判断「这个包是不是真在跑游戏」。
> 本文只写**能执行的动作**和**可判定的结果**；不写计划，不写愿望。
>
> 版本基线：M299（大包「原位连接」进来，一个字节不拷｜M298：系统认领 `.xp3` +「用 GalBox 打开」入口｜M296：转场默认开、89 个 M2h 场景 0 未过）｜上一基线 M295（hooks 真的被调用 / 字节码计数 / 章节回览无 scenelist）｜最后更新：2026-12-13

---

## 1. 这是什么 / 不是什么

**是**：自研 iOS 端的 Kirikiri / KAGEX 运行时。把游戏自己的 `data.xp3`（或解包目录）交给它，它自己解析 TJS2 字节码、执行游戏自己的 `system/*.tjs`、自己解析 `.ks/.scn` 剧本、自己画图层（背景/立绘/对白框/按钮），并接受触屏点击。

判定「真跑」的三条硬标准（复验时逐条核）：

1. **剧本是游戏的**：对白文本、说话人、章节顺序全部来自包内 `.scn/.ks`，代码里没有硬编码剧情。
2. **UI 是游戏的**：标题页的 8 个按钮来自 `pimg`（真图像 + 真坐标命中），菜单/存档/历史是宿主按 KAG 语义绘制的层，不是预先摆好的固定按钮条。
3. **触屏有效**：点哪走哪——点标题「新游戏」进正文、点右下「菜单」开面板、点行执行存档/读档/设置。

**不是**（这四条被用户明确否决过，别往回退）：

- ❌ WKWebView 套壳、HTML 复刻 UI
- ❌ 「读剧本 → 自己排版 → 自设七按钮」的外壳
- ❌ 只载入剧本静态展示、不执行 KAG tag
- ❌ 复刻 Kirikiri 的全部行为（目标是跑通真实流通包，不是兼容层大全）

---

## 2. 架构与目录

```
data.xp3 / 解包目录
      │  XP3Archive / 目录直读
      ▼
 HostBridge (C++)  ── 注册原生类：Storages / Scripts / System / Layer / Window / KAGParser …
      │
      ├─ TJS2 官方核心（native/TJS2/src，vendored，改动用 PATCHES.md 记录）
      │        └─ 执行游戏自己的 system/*.tjs + main/*.tjs
      │
      ├─ KAG 语义层（native/KAG/src/system/GalBox*.tjs，11 个内嵌骨架）
      │        解析 tag、维护 message/layer 状态机、面板模态、存档槽
      │
      ├─ Engine：ScnEngine（.scn 二进制剧本）、KagEngine（.ks）、
      │          SpriteLoader / CharacterSprite（立绘合成）、TlgDecoder、Audio
      │
      └─ 画布快照：GalBoxTJS2VisualSnapshot() → 图层数组（left/top/ops/位图）
               ├─ iOS：VisualSceneView.swift 按 seq 叠 UIView
               └─ Linux：realplay_dump 落 JSON → tools/render_visual.py 合成 PNG
```

关键路径：

| 路径 | 作用 |
| --- | --- |
| `native/TJS2/src/` | 官方 TJS2 核心（1.5 MB），改动见 `native/TJS2/PATCHES.md` |
| `native/Host/HostBridge.cpp` | 最大的一块：原生类注册、Storages、面板层（`GbUiPanelSync`）、`GALBOX_TAPS` 脚本化点按 |
| `native/Host/realplay_dump.cpp` | 无头真跑器：喂段、拍帧、写 JSON |
| `native/Host/ShimSources.cpp` | **生成物**，由 `tools/gen_shim_sources.py` 从 11 个 `.tjs` 生成 |
| `native/KAG/src/system/GalBox*.tjs` | 骨架真源（改这里，不要改 ShimSources.cpp） |
| `ios-native/GalBoxNative/` | UIKit 壳：`LibraryViewController` 导入包、`GameViewController` + `VisualSceneView` 呈现与触屏 |
| `tools/build_dumper.sh` | 一键编 `realplay_dump` |
| `tools/reverify.sh` | 一键复验：编真跑器 → 拍 70 帧 → 出六屏 → 跑静态判据，打印 PASS/FAIL |
| `tools/render_visual.py` | 帧 JSON → PNG（与 `VisualSceneView.swift` 语义一致） |
| `tools/build_tjs2_test.sh` | M0–M2h 自测矩阵（CI 与本地同一套） |
| `.github/workflows/build-native-ipa.yml` | 出包：ubuntu 自测 job + macOS 打包 job |

---

## 3. 环境

**Linux（自验，推荐）**

```bash
python3 -c "import PIL; print(PIL.__version__)"   # 渲染 PNG 需要 Pillow
clang++ --version || g++ --version                # 任一即可，脚本会自动回退
# 依赖：zlib、pthread；无网络依赖（TJS2 已 vendored）
```

**macOS（出包）**：Xcode + `xcodebuild`，部署目标 iOS 15.0，Bundle ID `com.galbox.native`。

**真包切片**（复验必须有游戏数据，仓库里不带）：

```bash
python3 tools/xp3_extract.py summary /path/data.xp3          # 只读索引，几秒
python3 tools/xp3_extract.py slice  /path/data.xp3 ../work/rp 60   # 60 MB 预算
```

切片产出：脚本全量（`--scripts-only`，576 个脚本）+ `bgimage/` + `fgimage/` 立绘（414 个 `.tlg`），共 1233 个文件 / 209 MB，够跑标题 → 正文 → 面板全流程且**立绘能出图**。**不需要**手动往 `system/` 拷骨架：包里没有骨架时，11 个骨架自动用内嵌源码装上。

> 只切脚本（不带 `fgimage/`）也能跑通启动与面板，但正文里的立绘会是 `readfail:fgimage/…tlg`（切片缺文件，不是解码失败）。六屏里的「芦花立绘」必须带 `fgimage/`。

---

## 4. 复现路径（三个命令）

> **只想验收，不想照着下面一步步跑**：解压证据包后一条命令就够，它把「包完整性 + 全部判据 + 全部反例」
> 串起来，任何一项红就返回非 0：
>
> ```bash
> unzip galbox-evidence-m297.zip && cd bundle
> python3 tools/accept.py                       # 已经在 bundle 里
> python3 tools/accept.py --zip ../galbox-evidence-m297.zip   # 或直接对着 zip
> ```
>
> 仓库里可以对静态校验三件套跑同一条：`python3 tools/accept.py --repo`。
> 下面 4.1–4.3 是从零自己拍一套帧时才需要的。

### 4.1 编真跑器

```bash
# 首次：编 TJS2 静态库（顺带跑 M0–M2h 自测）
M2H_SOFT=1 bash tools/build_tjs2_test.sh

# 编/重编 realplay_dump（改过 .tjs 必须重跑，它会把骨架重新生成进二进制）
bash tools/build_dumper.sh            # 增量
bash tools/build_dumper.sh --clean    # 全量
```

产物：`native/TJS2/build/realplay_dump`。

### 4.2 拍帧

```bash
cd repo
printf 'try { kag.process("custom.ks","*title"); } catch(e) {}' > /tmp/probe.tjs

GALBOX_TAPS="3:167,355" \
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE=/tmp/probe.tjs \
./native/TJS2/build/realplay_dump ../work/rp /tmp/run 70 1920 1080
```

参数：`<包目录> <输出目录> [帧数] [宽] [高]`；默认 40 帧 / 1920×1080。

| 环境变量 | 作用 |
| --- | --- |
| `GALBOX_TAPS="帧:x,y;帧:x,y"` | 玩家操作脚本：在第 N 帧把点击投到 (x,y)。坐标是 1920×1080 舞台坐标 |
| `GALBOX_AUTOLOAD=1` | 自动 `kag.process("custom.ks")` 进游戏入口 |
| `GALBOX_PROBE=/tmp/probe.tjs` | 启动后执行的探针脚本（上面那行就是进标题） |
| `GALBOX_GLOBAL_FN_FALLBACK=1` | 全局函数名解析兜底（真包需要） |
| `GALBOX_DEBUG_ECHO=1` | 回显游戏内部状态 |
| `GALBOX_EXC_LOG=1` / `GALBOX_ERR_BT` | 异常与调用栈诊断 |
| `GALBOX_NO_SHIM=1` | 整组骨架不装（排查用，正常别开） |

输出：

- `/tmp/run/frames/f000.json …`：每帧图层快照（`layers[].ops[]` 里是 `drawText` / `fillRect` / 位图）
- 每帧一行诊断（stdout），字段含义：

```
|mo=_menuOpen,,动作序号       菜单状态机
|slot=_slotOpen,_slotMode,..  存档槽面板
|set=_setOpen,_setGapIdx,..   设置面板
|chap=_chapOpen,...           章节回览
|sb=                         剧本喂段日志（400 字上限）
|sp=播放次数,错误数,错误串     剧本执行
|bgs= / fgs= / fgl=           背景 / 立绘 / 立绘层数
```

### 4.3 出图

```bash
python3 tools/render_visual.py /tmp/run/frames /tmp/run/png --scale 0.75 --only 3
# --only 只认纯数字帧号（30），不认 f030
```

渲染语义与 `VisualSceneView.swift` 一一对应：按 `seq` 叠层、绝对坐标=父链 left/top 累加、层内裁剪、`opacity/255`、`visible=false` 不画。

**关于「预览图字号偏大」**：M293 复核时实测过，这句旧结论**不成立**。同一帧 `f030` 的对白 op 是 `size=30`，渲染出来的墨迹高度 28 px（≈0.93 em，CJK 正常比例），与 iOS 的 `UIFont.systemFont(ofSize:)` 一致；旧结论来自更早一版渲染器把「op 没带 size」的行回退成 `层高/4`（200 高的消息层 → 50 px，正好看着大 ~1.5 倍）。现在没有不带 size 的 drawText，回退分支也改成与 `VisualSceneView.swift` 的 `fontSize(for:)`（层高/14）一致。**判排版仍以真机为准，判内容以帧 JSON 为准**。

---

## 5. 自测矩阵与当前结果

```bash
M2H_SOFT=1 bash tools/build_tjs2_test.sh   # CI 口径：M2h 降级告警，其余硬判
python3 tests/native.test.py               # 静态判据 + 闭环保真
python3 tests/ci.test.py                   # 出包链路预检（含 verify_ipa 正反例）
python3 tools/verify_native.py             # C++ 内核 + XP3 夹具
```

| 套件 | 覆盖 | 当前 |
| --- | --- | --- |
| M0 | TJS2 eval / 字节码 | ✅ |
| M1 / M1c / M1v | XP3 读取、HostBridge 边界、快照为空 | ✅ |
| M2a–M2g | 官方 system/*.tjs、Storages 自动路径、正则、Layer/Window 继承、KAGParser | ✅ |
| M2h | 91 个里程碑场景结果 | ⚠️ 80 OK / 7 未过（+4 条 BC 子项记 FAIL）|
| `native.test.py` | 静态结构判据 | ✅ |
| `ci.test.py` | ipa 结构与 plist | ✅ |

M2h 未过的 7 个（**均为「官方 KAG 源码链」里程碑套件与本项目自写骨架的口径差**，不影响真包游玩）：

```
NOLVOID  REALSPRITE  REALSCN  SYSHOOK  BC  BCCHAIN  BCENTRY
```

- `REALSPRITE`：夹具缺 `fgimage/funa/funa_0_1907.tlg`（数据缺口，不是代码）
- `REALTAP` / `REALTEXT` 已从「靠 `AdvanceTap` 当点击」改成真 `TapAt(960,540)`（M292：帧钟不再冒充点击），两个场景现在都过
- 其余 6 个：官方链期待的行为我们没有逐字实现（如 BC 系列的字节码边界用例）

CI 里这 7 个只降级为告警（`M2H_SOFT=1`），**本地不设该变量时仍是硬红**——这是有意保留的信号，别为了绿灯删用例。

---

## 6. 玩家视角复验清单

### 6.1 一键复现六屏

```bash
# M292：剧情只由真点击推进，所以「进正文」要真的连点（4-39 = 每帧点一次）。
GALBOX_TAPS="3:167,355;4-39:960,540;\
40:1868,1044;44:200,900;\
50:1868,1044;52:960,332;54:200,900;\
56:1868,1044;58:960,420;60:200,900;\
62:1868,1044;64:960,640;70:200,900" \
GALBOX_AUTOLOAD=1 GALBOX_GLOBAL_FN_FALLBACK=1 GALBOX_PROBE=/tmp/probe.tjs \
./native/TJS2/build/realplay_dump ../work/rp /tmp/prev 70 1920 1080
```

（同一条链路已封装：`bash tools/reverify.sh quick`，产物落 `/tmp/galbox-reverify`，末尾打印 PASS/FAIL 汇总。）

对应产物（帧号 → 界面）：

| 帧 | 操作 | 应看到 | 参考图 |
| --- | --- | --- | --- |
| 2 | — | 标题页：千恋＊万花 主视觉 + 8 个按钮 | `docs/previews/01-title.png` |
| 30 | 点 167,355 进新游戏，再连点正文 | 青空背景 + 芦花立绘（三块 `.tlg` 合成）+ 旁白/对白 + 右下「菜单」 | `docs/previews/02-play.png` |
| 41 | 点 1868,1044 开菜单 | 十行面板：存档/读档/历史/快进/自动/快速存档/快速读档/设置/章节回览/返回 | `docs/previews/03-menu.png` |
| 53 | 开菜单 → 点「存档」（y=332） | 「存档到哪个槽」+ 槽 1/2/3（空） | `docs/previews/04-slot.png` |
| 59 | 开菜单 → 点「历史」（y=420） | 一屏 10 行真读过的对白 + 页码「历史 63-74 / 74」，点面板外可关 | `docs/previews/05-history.png` |
| 65 | 开菜单 → 点「设置」（y=640） | 自动间隔 / 字号 / 返回 三行可点 | `docs/previews/06-settings.png` |
| — | 开菜单 → 点「章节回览」（y=684） | 标题「章节回览」+ **包里真有的章**（切片 3 章：`001・アーサー王ver1.07` / `002・祟り神ver1.08` / `003・巫女の秘密ver1.11`）+ 当前章 ▶ + 末行「× 关闭」 | `docs/previews/07-chapters.png` |

### 6.2 触屏命中表（1920×1080，改 UI 后必须同步改这张表）

| 目标 | 命中区 / 坐标 |
| --- | --- |
| 标题「新游戏」 | (167, 355)（来自 `pimg` 的 `@newgame 64,328`） |
| 正文「菜单」按钮 | 1832–1904 × 1024–1064 → 点 (1868, 1044) |
| 菜单第 i 行（i=0…9） | y = 310 + 44i：332 存档、376 读档、420 历史、464 快进、508 自动、552 快速存档、596 快速读档、640 设置、684 章节回览、728 返回；面板 360×472，左上 (780, 304) |
| 存档槽 / 设置 第 i 行 | y = 496 + 44i：518 / 562 / 606 |
| 历史面板 | 560×520 居中，行高 36，正文首行 y=112，一屏 10 行 |
| 章节回览 | 宽 520，高按章数算（`48 + 32*(n+1) + 16`，切片 3 章 → 192，左上 700,444）；标题 y=8、正文首行 y=48、行高 32 ⇒ 第 i 章点 y=(面板 y)+64+32i（3 章时 508/540/572），「× 关闭」在下一行（604）；面板外任意点＝关 |
| 关闭面板 | 点面板外的任意处都能关（菜单/槽/章节回览） |

### 6.3 通过判据（700 帧长跑，实测值可对照）

```bash
GALBOX_TAPS="3:167,355;<连续点屏 4..59 各一帧 960,540>" \
... ./realplay_dump ../work/rp /tmp/acc 701 1920 1080
```

| 指标 | 阈值 | 参考实测（`/tmp/accD`） |
| --- | --- | --- |
| 崩溃 / 断言 | 0 | 0 |
| 资源读取失败 | 0 | 0 |
| 有图像的帧 | 100% | 701 / 701 |
| 落字对白 | > 1000 句 | 1358 句 |
| 喂段 | > 500 | 595 段 |
| 音频 cue | 有时序不丢 | 1786 条 |
| 面板打开期间剧情推进 | 0 句（模态） | 符合 |
| 「画面不动」区间 | 只允许面板打开期间 | 符合 |

已知良性噪声：`custom.ks:97` 每次启动抛 2 次 `Cannot convert ((int)13 to Object)`（发生在 `[begintrans]`/`[endtrans]`），流程与画面不受影响。

### 6.4 八项历史缺陷回归（这八条曾经真的坏过）

| # | 症状 | 现在怎么判它真的好了 |
| --- | --- | --- |
| 1 | 设置面板「点得开、看不见」 | 帧 JSON 里出现 `@@ui:panel` 文字 op，且 `set=` 非 0 |
| 2 | 开面板时剧情自己在播 | 面板打开的那些帧 `dialogLines` / `lastDialog` / 屏上文字三者都不动（`check_frames.py --modal`）|
| 3 | 读档只拨游标、不换剧本 | 存档在 A 章 → 播到 B 章 → 读档 → 回到 A 章那句 |
| 4 | 章节播完跳回本章开头重播 | 长跑 300+ 帧，同一段 `.scn` 不被从头重开 |
| 5 | 面板文字画两遍（鬼影） | 面板帧里同一句只出现一次 |
| 6 | 章节回览关不掉 | 点「× 关闭」或面板外都能关，关后剧情继续 |
| 7 | 面板被立绘压在下面 | 面板帧的 `seq` 大于所有立绘层 |
| 8 | 历史/设置面板「点外面关不掉」，且残留面板继续吃点击（表现为「菜单开得了、设置点不开」） | 开历史 → 点面板外 → 再开菜单 → 点设置，65 帧内必须出现「设置」面板（M289 修的正是这条） |

---

## 7. 交付物与出包

| 产物 | 位置 / 链接 | 校验 |
| --- | --- | --- |
| ad-hoc ipa | `galbox_out_new/GalBoxNative-adhoc.ipa` | 1,821,554 B，md5 `7d49de5d0927c7fe8ad6c8d2fe123577` |
| unsigned ipa | `galbox_out_new/GalBoxNative-unsigned.ipa` | 1,799,853 B，md5 `8929c1d54de5b305a80a2820f0f6c56f` |
| CI 运行 | run `48801224349`（Linux 自测 + macOS 打包全绿） | `GalBoxBuild = 645b5be` |
| 验收报告 | `docs/acceptance/GalBox-验收报告-M287.md` | 701 帧数据 + 7 项修复说明 |
| 界面预览 | `docs/previews/01-title.png … 06-settings.png` | 1920×1080 渲染帧 |

plist 事实：`com.galbox.native`、显示名「GalBox 原生」、`CFBundleShortVersionString 1.0`、`CFBundleVersion 1`、`MinimumOSVersion 15.0`。

出包链路：

```bash
bash tools/prepare_ci_repo.py      # 把工程整理成可 push 的干净仓库
git push origin HEAD:main           # 触发 .github/workflows/build-native-ipa.yml
# artifact: GalBoxNative-ios27-sideload（内含两版 ipa）+ GalBoxNative-build-log
```

**坑**：macOS runner 只能用 `macos-15-intel`。`macos-latest` / `macos-15` / `macos-26` / `macos-13` 全部 queued → cancelled，ipa 永远出不来。

---

## 8. 已知边界（复验时不要当 bug 报）

| 级别 | 现象 | 说明 |
| --- | --- | --- |
| P3 | 切片集缺后段章节（如 `523・サブ－芦花（after）`） | **数据缺口**：切片只带 `001/002/003` 三本 `.scn`（`work/rp/scn` 共 6 个文件），scenelist 里另外 89 本不在包里。播到章尾停在最后一句，不报错不崩；完整包的 `data.xp3` 里有全本 |
| P2 | BGM 名对不上（`bgm01` vs 包里的 `BGM46.opus`） | 剧本里是 `[playbgm storage="bgm01"]`，切片里只有 `BGM46/52/54.opus.sli` 三个文件。**M297 更正**：先前写的「别名表在 TJS2100 字节码里」**没有证据** —— 把整个切片按 UTF-8 与 UTF-16LE 各搜了一遍，`bgm01` 只出现在 `scn/001・アーサー王ver1.07.ks.scn` 里，`BGM46` 在任何文件里都搜不到，`system/BGM.tjs`（TJS2100 字节码）里也没有 `bgm0x`/`BGMxx` 字符串。也就是说**切片里根本不存在这张映射表**，那 3 个 `BGM*.opus` 是切片时挑的，剧本从没引用它们；完整包里有没有别名表**未验证**（要拿到 `data.xp3` 才能查）。宿主侧把 storage 原样交给平台（`GBEngineBridge.mm` 的 `gArchive.resolveResource`），补扩展名/别名的逻辑在 iOS 侧，本机无法测 |
| P3 | 切片集没有 `bgm/`、`sound/` 音频本体 | 只有 `.sli` 索引（16 K / 84 K）。`voice/` 里带 33 个 `.ogg` 样本，解码链路已实测出声（见附录 H）；要整包出声必须用完整包 |
| P3 | 原位连接的文件被挪走/改名后打不开 | 书签指向的是路径本身，移动即失效。列表里点开时会重新探测，读不到就退回「拷贝进 App」；**不会**自动修书签（真机未验证「挪走后提示是否正确」） |
| P3 | E-mote 立绘动效未实现 | 该作 `Plugins.link("motionplayer.dll")`，动效数据（`.psb`）不在切片里；静态立绘（`.tlg` 合成）正常 |

> M293 已修并移出本表：**读档落点差 1–3 句**、**章节回览显示 `com_part_2:2`**、**预览图字号偏大（旧结论不成立，见 4.3）**。修法与实测见附录 H。
>
> M296 已修并移出本表：**换场转场默认关闭**。M295 那句「400 次点击推不动下一句」不成立 ——
> 是判据拿帧钟冒充点击（M292 已改 `TapAt`，但结论没跟着改）。转场现在**默认开**，
> 硬切对照用 `GALBOX_NOTRANS=1`。见附录 J。
>
> M295 起 **M2h 里程碑套件全绿**（89 个场景 0 未过）。原先挂着的 7 条里有 3 条是真缺陷、4 条是判据本身写错，逐条见附录 I。

---

## 9. 排障（TJS2 移植的坑，几乎都在这几条）

改 `.tjs` 后的正确顺序：**改 `native/KAG/src/system/*.tjs` → `bash tools/build_dumper.sh`（内部会跑 `gen_shim_sources.py`）**。只改 `.tjs` 不重编，跑的还是旧骨架——最常见的「假红」。

| 坑 | 现象 | 处理 |
| --- | --- | --- |
| 数组字符串下标赋值 | 静默丢弃，不报错 | 改用具名成员或 `push` |
| 函数实参里的数组字面量 `f([])` | 抛异常 | 先赋给局部变量再传 |
| `obj["算出来的成员名"]` 读 | 抛 | 用 `if/else` 分支固定成员名 |
| 空串取 `.length` | SIGSEGV | 先判空 |
| `ttstr(const char*)` 带 CJK | 乱码（走本地代码页） | `ttstr(Utf8ToWide(s).c_str())` |
| 往 `parentLayer.window` 写成员 | 抛 | 改走宿主方法 |
| 删语句时调用跨两行 | 删首行留下孤立实参 → 语法错，整类不建立 | 删整段，或删后跑一次自测 |
| `global.X = class X{}` 整段 | 编译失败 | 分开声明 |
| `new` 一个 function 对象 | INVALIDTYPE | 用 `new` 真正的 class |
| `kag.process("custom.ks")` 直接进 | `selopt` 前 SIGSEGV | 走 `sysjump title` 链路 |
| `/tmp` 被清空 | 探针 / 帧目录消失 | 探针每次重写；产物落 `work/` 或 `docs/` |
| `grep -q` 配 `set -o pipefail` | 假红（SIGPIPE） | 先落清单文件再 grep |

---

## 10. 复验结论怎么写

按「跑通 / 未跑通」两栏写，每条附**命令 + 帧号 + 证据路径**，不要只写「正常」。最低要求：

1. 第 4 节三条命令的退出码
2. 第 6.1 六屏是否与 `docs/previews/` 一致
3. 第 6.3 七项指标实测值
4. 第 6.4 八条回归逐条通过/失败
5. 第 5 节自测矩阵结果（含 M2h 7 个未过场景当前状态）

> 开工前先跑附录 A 的三行自检。历史上真出现过「拿旧快照按新手册复验」导致全项失败，那不是代码问题。

---

## 附录 A · 先确认你在对的那棵树上（30 秒自检）

这套工程有过一次真实的误判：复验方拿到的是另一份更早的开发快照（`D:/galbox/repo`，HEAD `aef08e5` / M2e-43），里面没有 `realplay_dump.cpp`、没有 `reverify.sh`、也没有这份手册，于是「按手册复验」必然全项失败——那不是代码回归，是**树不对**。

开工前先跑这三行，三条都对再往下做：

```bash
git log --oneline -1                 # 应为 dbb2766 或其后继；出现 aef08e5 之类就是旧快照
git ls-remote origin HEAD            # 远端 HEAD 必须与本机 HEAD 一致
ls tools/build_dumper.sh tools/reverify.sh tools/render_visual.py tools/xp3_extract.py \
   native/Host/realplay_dump.cpp docs/previews/01-title.png docs/PROJECT.md
```

判定口径：

| 现象 | 含义 | 处理 |
| --- | --- | --- |
| 上面 `ls` 有任一缺失 | 你不在手册对应的版本上 | `git fetch --all && git reset --hard origin/main`，或直接用附录 B 的源码包 |
| `git log -1` 是 `aef08e5`（M2e-43） | 早期开发快照，真跑工具尚未入库 | 同上 |
| `native.test.py` 报 1196 PASS / 2 FAIL | 旧树 + 工作区有未提交改动（`startup.tjs` / `HostBridge.cpp` 探针串） | 正常树上是 1594 PASS / 0 FAIL |

**正常树上的基准数字**（复验方应能复现，误差只允许出现在 M2h）：

| 命令 | 期望 |
| --- | --- |
| `python3 tests/native.test.py` | 1594 PASS / 0 FAIL，exit 0 |
| `python3 tests/ci.test.py` | 59 PASS / 0 FAIL，exit 0 |
| `bash tools/reverify.sh quick` | 17 PASS / 0 FAIL |

## 附录 B · 拿不到 GitHub 时的离线源码包

由当前 HEAD 现打，不要用「上次留的包」（那就是旧快照的来源）：

```bash
git archive --format=zip --prefix=galbox/ -o galbox-src.zip HEAD
unzip -l galbox-src.zip | grep -E "build_dumper|reverify|realplay_dump|previews/01"
```

四条都命中才算包是对的。交付时若另给了 zip，以「交付消息里的 sha256」为准校验：

```bash
sha256sum galbox-src.zip     # 与交付消息一致
```

解压即仓库根，`tools/`、`docs/`、`native/Host/realplay_dump.cpp` 齐全，不依赖 `.git`。

## 附录 C · Linux 复验环境（Windows 上请走 WSL）

本工程的真跑器是 POSIX 目标（`-DTJS2_POSIX`、`pthread`、`zlib`），**MSVC 编不了**；`clang++` 与 Pillow 是硬前置：

```bash
sudo apt-get install -y clang zlib1g-dev python3-pil unzip
clang++ --version && python3 -c "import PIL; print(PIL.__version__)"
```

在 Windows 上不要试图用 MSVC 跑 `build_tjs2_test.sh` / `build_dumper.sh`——那会得到「clang++ not found」的一串红，和代码无关。走 WSL Ubuntu，或在有 clang++ 的 Linux 机器上跑。

`GALBOX_PROBE`、`GALBOX_TAPS` 里的路径用 POSIX 写法；包目录可以是 Windows 路径挂载后的 `/mnt/d/galbox/...`，但**切片目录必须在 WSL 本地盘**（`/mnt` 的 9p 文件系统读 800+ 小文件会把 70 帧跑成几分钟）。

---

## 附录 D · 在 Windows 上能复验到哪、不能到哪

Windows 侧（WinLibs clang + POSIX 兼容桩）已经做到的事实（实测，2026-12-12）：

| 项 | 结果 |
| --- | --- |
| `tests/native.test.py` | 1594 PASS / 0 FAIL（与 Linux 完全一致） |
| `tests/ci.test.py` | 59 PASS / 0 FAIL |
| M0–M2h 矩阵（`M2H_SOFT=1`） | exit 0，`libtjs2.a` 36 个 obj / 10.6 MB |
| `tools/build_dumper.sh` | `realplay_dump.exe` 9.6 MB 编出，启动链 ok、UI 建层（可见层 0 → 82）、35 条音频 cue |
| **绘制指令** | **0 条**；日志 `custom.ks Cannot convert ((int)13 to Object)` |

**结论：Windows 可以判「编译 / 启动 / 建层 / 剧本推进」，不能判「画面」。**

原因是硬契约，不是缺陷：`native/TJS2/tjs2_compat.h:38` 明写 `tjs_char` 由 `tjsTypes.h` 定为 `wchar_t`（4 字节），`TJS_W(X)=L##X`。Windows 的 `wchar_t` 是 2 字节（MSVC / MinGW ABI 都如此），文字测量与 `drawText` 路径在宽字符宽度上换算错位，于是层建起来了、绘制 op 全部抛掉。

一个可交叉验证的旁证：Linux 上这条良性异常打在 `custom.ks:97`（`[begintrans]`/`[endtrans]`），Windows 上打在 `custom.ks:199`。同一份脚本、抛点不同，说明走的不是同一条转换路径。

所以像素级判据只有两条路：

1. **Linux（官方口径）**：按第 4 节跑 71 帧，`bash tools/reverify.sh quick` → 17 PASS / 0 FAIL；
2. **离线证据包（没有 Linux 也能判）**：用交付的 `frames/*.json`（71 帧画布快照）+ `python3 tools/check_frames.py <frames>`，纯 JSON 判据、不需要 clang / Pillow / 真包，期望 **18 PASS / 0 FAIL**。

`tools/check_frames.py` 判的就是手册 6.1 六屏与 6.4 #2 模态冻结：菜单十行齐全、存档槽三行、历史 ≥12 行、设置三行、面板打开期间对白不前进。

---

## 附录 E · 判据脚本自己也要被判（M290 / M291 / M292）

`tools/check_frames.py` 第一版用 `any(m in x)` 判菜单十行，复验方 2026-12-12 抓到一个真漏洞：**「快速存档」含「存档」、「快速读档」含「读档」**，所以删掉「存档」那一行仍然 18 PASS。已改成逐行精确匹配（`x == m` 或 `x` 以 `m + "："` 开头，后者只给「快进」「自动」这类带值的行动态）。

修完必须双向验，只验正向等于没验。M292 之后正向判据共 **78 条**，反向例由 `tools/selftest_check_frames.py` 自动跑（每条都在临时副本上改坏，不动原包）：

| # | 反例（改坏什么） | 期望报 |
| --- | --- | --- |
| 1 | 删 `f053` 的「槽 3（空）」整行 | 槽 1 / 2 / 3 不全 |
| 2 | 删 `f059` 的 4 行历史对白 | 历史对白行 不足 |
| 3 | 删 `f065` 的「设置」标题行 | 设置三行 不全 |
| 4 | 删 `f041` 的「存档」行 | 菜单十行 缺「存档」 |
| 5 | 改写面板开着那帧屏上对白（字段不动） | 屏上对白行未被改写 |
| 6 | 无点击连拍中间偷推一句 `dialogLines` | 无点击期间对白行号一字未动 |
| 7 | 挑一个**没点过**的帧偷推剧情 | 没点就动了 |
| 8 | 删掉 `taps.log` 里一条点击记录 | 没点就动了 |

实测：正向 `78 PASS / 0 FAIL`，8 条反向全部按预期变红（`selftest` 合计 `9 PASS / 0 FAIL`）。

第 7、8 条是 M292 的「点击闸门」判据：不猜脚本，直接拿真跑器写下的 `taps.log`（只在**真点击**的帧写 `== tap N ==`）当事实来源，要求每一处 `dialogLines` 变化都落在一个真点过的帧上，且一次点击最多推一段（`|Δ| ≤ 4`，实测一句 = 2）。

另外两条历史证据仍要保留：Windows 空帧（有层、无 `drawText`）跑判据得 `7 PASS / 11 FAIL`——它同时是附录 D 边界的证据；M290 那次「删存档 → 17/1 精确报缺 `存档`」也仍然是这套判据的基线。

## 附录 F · 证据包怎么拿到（避开登录墙）

证据包 = `frames/` 71 帧 JSON + 六屏 PNG + `frames.tsv` + `audio_cues.tsv` + `boot.json` + `tools/check_frames.py`（自包含，解压即可跑）。

三条获取路径，按可靠性排序：

1. **直接落到本机**：在目标机器上 `curl -L -o evidence.zip "<交付链接>"`，再 `unzip`。链接是 CDN 直链，不带登录态；用浏览器点开若要求登录，是浏览器侧的问题，用命令行取。
2. **仓库内的等价物**：`docs/previews/01-title.png … 06-settings.png` 是同一批帧的渲染结果（内容一致，不含 JSON）。要 JSON 就在有 Linux 的机器上按第 4 节重拍 71 帧，命令与 tap 脚本都在 6.1。
3. **只判文本层**：`frames.tsv` 已经含每帧 `layers / imgs / textOps / dialog / cues`，用它对照 6.3 的阈值即可，不必解 JSON。

校验：`sha256sum -c SHA256SUMS`（包里自带，83 个文件全部 OK）。

---

## 附录 G · P1 已修：剧情不等点击、自己往下播（M292）

复验方 2026-12-12 压「模态判据」时暴露出一个比判据更严重的问题：**不给任何点击，剧情也会自己走完**。M292 已定位并修掉。

### G.1 症状（修之前）

`GALBOX_TAPS` 只在第 3 帧点了一次「新游戏」，`dialogLines` 逐帧往上爬：

```
f003=2  f004=3  f005=4  f006=5  …  f040=76  f041=76（开菜单）… f045=80  f046=82
```

### G.2 根因（不是 idle pump，是「帧钟冒充点击」）

真跑器（和 App 的主循环）每帧都会调一次 `GalBoxTJS2AdvanceTap()`，本意是「宿主帧钟」：补一拍动画、让转场/定时器往前走。但这一整段点击逻辑**从来不分「玩家真的点了」还是「只是过了一帧」**：

- 喂段（`_scnSegPlay()`）每帧无条件跑一次 → 每帧多一句；
- `before == mWait → onPrimaryClick()`、`before != mRun → processGo()` 也是每帧都发。

`[wait]`/`[l]` 其实**是**把导体按在 `mWait` 的，问题在于下一秒帧钟又替玩家点了一下，把它解开。所以之前所有「点一下走一句」的证据，实际是「每帧走一句」，点击只是恰好叠在上面。

之前三次尝试（`menupicked` 冻结、喂段加 `status != mWait`、喂段加 `clicked==1` 变量未定义）都没打中，因为漏了 `preModal` / 帧钟这两条路径。

### G.3 修法（`native/Host/HostBridge.cpp` + `realplay_dump.cpp`）

1. **点击脉冲**：`GalBoxTJS2TapAt()` 在调 `_tapAt` 之前竖 `global.__galboxClickPulse = 1`；`AdvanceTap` 每拍读一次就清，得到 `clicked`。没脉冲就是帧钟（`clicked == 0`）。
2. **三处推进全部只认 `clicked`**：喂段（`_frozen` 那条）、`onPrimaryClick` / `processGo` 决策、快进循环前的第二次喂段（`_frozen2` 那条）。快进（`_fastOn`）不受影响——那是玩家在菜单里主动开的。
3. **关面板那一下不翻页**：`TapAt` 在 `_tapAt` 之前把「面板当时开着吗」记进 `global.__galboxClickModal`，`AdvanceTap` 用这份 **pre-tap 快照**（`preModal`）挡推进。否则点面板外面关闭时，代码读到的已经是「面板已关」，会顺手把剧情推一句（实测每关一次 +2）。
4. **`taps.log` 只记真点击**：dumper 原来每帧都写 `== tap N ==`，于是日志根本分不出点没点。现在只有真的调过 `TapAt` 的帧才写。
5. **连点段语法**：`GALBOX_TAPS` 支持 `起-止:横,纵`（每帧点一次）。剧情改由点击驱动后，进正文就得真的连点——这是「玩家一直在点」，不是宿主偷偷喂段。

### G.4 修完的实测

| 场景 | 修前 | 修后 |
| --- | --- | --- |
| 20 帧只点一次「新游戏」 | `dialogLines` 2→36（每帧 +1） | `f003..f020` 恒为 **2**，`lastDialog` 一个字没变 ✅ |
| 只在 f003/f006/f009 各点一次 | 一直自己播 | `2 → 4 → 6`，每次点击 **+2（一句）**，两次点击之间完全不动 ✅ |
| 面板开着连点 5 帧 | 每点一下背景剧情往前一句 | `dialogLines` 恒为 74，关面板那一下也不推 ✅ |

判据（`tools/check_frames.py`）：新增「点击闸门」（拿 `taps.log` 当事实来源，推进必须落在真点击帧上、一次最多一段）与「无点击冻结」（`--idle` 连拍集 `f003..f020` 一行不动）。两条都有反向例：偷推一句、删一条点击记录 → 立刻红。

### G.5 顺带修掉的两处（同一批）

- **六屏里的立绘缺失**：切片只带 26 个 `.tlg`，正文的 `fgimage/６芦花/芦花a_0_683.tlg` 读不到，帧里是 `readfail:fgimage/…`。补进 `fgimage/`（414 个 `.tlg`）后立绘正常合成。这是切片内容问题，不是解码器问题。
- **历史面板判据口径**：原来按「≥12 个带「」的 drawText」判，把面板后面那条 message box 也算进去了。现在数面板正文行（`y ≥ 100`，一屏 10 行）+ 其中至少 8 行是带「」的对白，删 4 行就会红。

---

## 附录 H · M293：章节回览 / 读档落点 / 预览字号（三条已收口）

### H.1 章节回览：列内部 chunk 标签 + 面板一个字都不画

复验方看到的是 `com_part_2:2` 这种名字。实际是**两个问题叠在一起**：

1. **面板根本没画**：`_chapOpenPanel` 只算出 `nm`/`seen` 就丢掉，从来没有 `GalBoxVisual.note("@@ui:panel=…")` —— `_chapOpen=1` 但屏幕上一块空板（诊断串 `chap=1,5,0,-1,-1`，`@@ui:panel` 一条都没发）。
2. **名字来源错**：`nm` 取的是 `GalBoxVisual.scnLabelName(i)`，那是 KAG 内部 chunk 标签（`com_part_1:2`、`dummy1`）。真章名在 `scn/scenelist.scn`，`GalBoxVisual.scnFlow()` 的条目带 `storage`/`target`/`title`。

修法（`native/KAG/src/system/GalBoxKAGParser.tjs`，**不要改 `ShimSources.cpp`，它是 `gen_shim_sources.py` 的生成物**）：

- `_chapTitleOf(e)`：取 `e.title`，只砍尾部 `.ks`/`.scn`（版本号 `ver1.07` 必须留着，玩家靠它认章）。
- `_chapKey(st)`：把 `scn/xxx.ks.scn` 与 scenelist 的 `xxx.ks` 归一成同一个键（去目录、去 `.scn`）。`_scnPlayStorage` 与 `_chapStor` 是两种写法，不归一就永远比不中，当前章恒为 -1、全是 ○。
- `_chapOpenPanel()`：按 `_flowList` 去重成一章一本（scenelist 869 条场景块 → 92 个 storage），标题 + 9 行 + 「× 关闭」一次性发 `@@ui:panel`。
- **行几何**：标题在层内 y=8，正文首行 y=48，行高 32（首版给了 y=12，标题和第一章直接糊在一起，预览图上能看见）。
- **未读不可跳**：`_chapAct` 先问 `GalBoxVisual.scnStorageRead(key)`（本章开播时 `markStorageRead` 会落一份 visited 占位，重启后仍在），没读过就 `_menuErr="chap:unread"` 并关面板 —— 和原版「回览不是剧透传送门」一致。当前章永远允许。
- 命中矩形同源：`ri = (y - (_chapY + _chapTop)) \ 32`，`ri 0…8` 跳章、`ri ≥ 9` 关闭、面板外也关闭。

**只列包里真有的章**：scenelist 有 92 个 storage，切片只带 001–003。列 92 行等于给玩家一屏「点哪个都没反应」的死章，所以 `_chapOpenPanel` 用 `_scnResolve(st) != ""` 过滤，面板高度也跟着 `48 + 32*(n+1) + 16` 收紧（3 章 = 520×192）。完整包仍是 92 章、面板 408 高。

实测（`docs/previews/07-chapters.png`）：切片里面板列 `▶ 001・アーサー王ver1.07` / `○ 002・祟り神ver1.08` / `○ 003・巫女の秘密ver1.11` / `× 关闭`（`chap=0,3,...`）；点未读的 002 → 面板关、剧本不换（`sb=` 仍是 001）；点当前章 → `chap=0,3,1,0,0`，剧情真回到本章开头；点「× 关闭」→ 只关面板、不推剧情。

### H.2 读档落点差 1–3 句

三层原因，缺一层都还是错的：

1. **游标语义**：游标是「下一段起点」，`_scnBegin` 会先把第 0 段画上屏。光把游标拨回去，屏幕还停在章节开头那句 —— 玩家看到的就是「差好几句」。→ 新增宿主方法 `scnRestoreLine()`，按游标倒查最后一句 Say/Narr 直接重画。
2. **`[jump]` 让线性下标失真**：段循环跟标签跳，存档只写「线性下标 52」，重开同一本后 52 落到另一条分支 —— 这才是「差 1–3 句」的真身。→ 存档改写 `storage\n cursor\n 标签锚\n 相对偏移`，读档按锚点还原（老存档没有后两行，退回裸游标）。
3. **读完还多喂一段**：`_applyLoad` 里换本成功就**不再** `_scnSegPlay()`，否则屏幕立刻推进到下一句。面板读档、快速读档统一走 `_applyLoad(i)`（快速读档原来漏了换本这一步）。

实测：存档时屏上「毕竟这是偏僻的山区…」，读档后仍是这一句，下一次点击才变成「原因之一便是在于这城镇风貌。」。

判据：`check_frames.py --chap/--slot` 新增 7 条（章节面板 5 条 + 存读档 2 条），反例 2 条（把章节名换回 `com_part_2:2`、把读档那一帧对白换掉）——都已证明会红，且章节判据是**逐帧**判的：「大部分帧对、个别帧错」也要红。

### H.3 预览图字号偏大（旧结论不成立）

实测 `f030` 的对白 op `size=30`，渲染墨迹高 28 px（0.93 em，CJK 正常比例），与 iOS `UIFont.systemFont(ofSize:)` 一致，**没有 1.5 倍差**。旧结论来自更早一版把「op 没带 size」回退成 `层高/4`（200 高的消息层 → 50 px）。现在回退值改成与 `VisualSceneView.swift` 的 `fontSize(for:)` 一致的 `层高/14`，且实际帧里已经没有不带 size 的 drawText。

### H.4 仍未收口的（数据缺口，不是代码缺口）

`bgm/`、`sound/` 在切片里只有 `.sli` 索引，`.opus`/`.ogg` 本体不在；`scn/` 只有 001–003 三本。解码与播放链路本身是通的：`tools/audio_build.py` 编译的 `audio_test --decode` 解真游戏语音 `work/rp/voice/akh108_001.ogg` 得到 252 531 帧（5.261 s）PCM，iOS 侧 `GameAudioOutput`（AVAudioEngine）负责出声。要整包有声、章节全须走完整 `data.xp3` 重建切片。

## 附录 I · M295：M2h 那 7 条到底坏在哪（3 条真缺陷 + 4 条判据写错）

起点是一句旧结论：「7 个 M2h 场景跑不了，脱离 `build_tjs2_test.sh` 单独跑起不来」。
M295 把调用参数按构建脚本的**同一顺序**重排（`tools/m2h_case.sh`，58 个位置参数一个个对上）
之后，7 条全部能复现 —— 旧结论是**拼错 argv 造成的假失败**，不是夹具链不可用。

### I.1 真缺陷：`f incontextof o;` 只绑上下文、不调用（hooks 一次都没执行过）

`ShimSources.cpp`/`GalBoxKAGParser.tjs` 里，`[syshook]` 派发写的是

```
hv incontextof kag;
```

TJS2 里这条语句**只返回一个绑定好 this 的闭包**，不会调用。官方自己的写法始终带括号：
`(Dictionary.assign incontextof taginfo)(elm, false)`（AnimationLayer.tjs:473）、
`(BGM_config incontextof this)();`（BGM.tjs:170）。

后果：`SystemHook` 命中计数一路在涨（`hit=1`），但 hook 体一次都没跑，而 try/catch 也不会报错
—— 表现就是「标题页命中数正常、画面全靠兜底」。真包的标题页 100% 由 hook 画，这条等于把
游戏自己的 UI 层整段旁路掉。

修法：两处都改成 `(hv[hi] incontextof kag)();` / `(hv incontextof kag)();`，并同步到
`native/KAG/src/system/GalBoxKAGParser.tjs`（`ShimSources.cpp` 是 `gen_shim_sources.py`
的生成物，改它等于白改）。

### I.2 真缺陷：章节回览在没有 `scenelist` 的包里打不开

切片/目录包常常没有 `scn/scenelist.scn`，`_scnFlowLoad()` 一失败就 `chap:no list`，
玩家点「章节回览」没有任何反应。新增宿主方法 `GalBoxVisual.scnFiles()`（枚举归档里真实的
`scn/*.scn`），面板在无索引时按目录列章 —— 与「只列包里真有的章」同一条原则，只换数据源。

配套两处：「清零已读」原来只清节点级 `gScnVisited`，清不到章节级
`__scn_visited_<hash>.txt`，于是「未读章不可跳」的判据在同一个存档目录跑第二次就失效；
新增 `clearStorageRead()`（内存表 + 落盘标记一起删，走 `galbox::host::RemoveStorage`，
路径解析与 `WriteAll` 同源）。「标记整本已读」也补上章节级。

### I.3 真缺陷（判据侧）：字节码加载计数只加在一条路径上

`execStorage` 有两条字节码入口：文件头嗅探（正常路径）和「源码编译失败后回退」。
嗅探那条只加 `gByteCodeScripts`（没人读的计数器），没加 `gByteCodeLoads`，
于是 BC / BCCHAIN / BCENTRY 三条场景明明**跑通了**（`lastText` 就是「字节码OK。」），
快照里却写着 `byteCodeLoads=0`。修法：嗅探路径也加 `++gByteCodeLoads`。

### I.4 判据写错的三处（都是「用旧接口验新语义」）

| 场景 | 旧断言 | 为什么必错 | 改成 |
| --- | --- | --- | --- |
| REALSCNTAP / REALSLOT | 用 `GalBoxTJS2AdvanceTap()` 当「玩家点了」 | M292 把喂段收紧到 `clicked==1`（只有带坐标的 `TapAt` 竖这个 pulse），因为 dumper 每帧都拿 AdvanceTap 当帧钟 —— 不收紧就是「不点也自动播」 | 改用 `GalBoxTJS2TapAt(640,620)`（消息框中心）。实测 idle=3 → 400 下后 136 帧；两格存档光标 116/145 各自读回 |
| REALSCN（转场位） | 无条件要求 `transCalls>5` | M260 起默认不发 `time/trans`（发了会把剧本掐断） | 按 `GALBOX_TRANS` 取值：默认要求 11111110，开关打开才要求 111111110（实测确为 111111110） |
| NOLVOID（负向对照） | fatal 必须含 `Cannot convert` | 现在是原生方法调用把 int 当 this，抛的是 `Invalid object context` —— 同一类「整数被当对象」 | 两种转换类错误都收，仍然要求「链在 `l` 标签炸 + 走 idle pump」 |
| REALSPRITE（表情位） | picks 里要有字面量 `表情` | M263 的语义是「`表情/表情` = 组里 visible=1 的那一层」（芳乃a face 01 → `真剣`），组容器本身不该挂 | 改判 picks 含 `真剣|`（边界匹配），命中即「脸真的换了」 |
| REALCHAPTER（未读行） | 点第 0 行必须跳不动 | 无 scenelist 时第 0 行就是**正在播的那一本**，「回本章开头」本来就允许 | 点第 1 行（`pick=153`） |

### I.5 修完的实测（同一台机，连续跑）

| 项 | 结果 |
| --- | --- |
| `M2H_COLLECT_ALL=1 bash tools/build_tjs2_test.sh` | **89 个场景 0 未过**（原来 7 条红），exit 0（M296 更正：先前写 88 是数漏了 `A` 这一条不带 `M2H_RESULT` 的） |
| `python3 tests/native.test.py` | 1594 / 0 |
| `python3 tests/ci.test.py` | 59 / 0 |
| `python3 tools/verify_native.py` | 53 / 0 |
| `bash tools/reverify.sh quick` | 23 / 0；`check_frames` 86 / 0；`selftest` 11 / 0 |

单场景复跑（不用整条构建链）：`tools/m2h_case.sh SYSHOOK`，可一次给多个场景名。

---

## 附录 J · M296：换场转场默认打开（旧结论「转场喂不动句子」不成立）

### J.1 先撤回一句旧话

§8 原来挂着一条 P2：「`GALBOX_TRANS=1` 时转场能走，但 400 次点击推不动下一句」。
这句话**不成立**，来源是把两件事混在一起：

- M260 写下这条时，REALSCNTAP 还在用 `GalBoxTJS2AdvanceTap()` 冒充点击。那个函数从 M292 起
  只当帧钟用（喂句子要求 `clicked==1`，只有带坐标的 `TapAt` 才竖 `__galboxClickPulse`），
  所以「推不动」纯粹是**一下都没点进去**，跟转场没关系。
- M292 换 `TapAt` 之后这一条其实已经好了，但 §8 那行没跟着改，一直留到 M295 复验时被照抄。

### J.2 这次做的验证（打开转场，全链路重跑）

| 项 | 结果 |
| --- | --- |
| `GALBOX_TRANS=1` 整跑 M2h | **89 个场景全部 exit 0**，0 条 `M2H_RESULT=FAIL`；REALSCN `probeValue=111111110`（转场位真的亮） |
| `GALBOX_TRANS=1 bash tools/reverify.sh quick` | 23 / 0；`check_frames` 86 / 0；`selftest` 11 / 0（加转场判据之前的数，加完是 89 / 13） |
| 真切片帧 | 71 帧里 **66 帧带 `transReports`**，对白一路到 **74 行**，`png` 三张关键帧色数 6.3–7.6 万（不是白屏） |
| `GALBOX_TRANS=1 tools/m2h_case.sh REALSCN` | REALSCNTAP 400 下推进 **3 → 136 帧**，与关闭转场时一致 |

结论：`KAGEnvBase.addAction` 这条历史死路早通了（M260 之后再没触发「致命的なエラー」），
转场只是把换场做成渐变，既不掐剧本也不卡喂句。

### J.3 改了什么

- `native/Engine/ScnEngine.cpp`：`[bg]` 的 `time=`/`trans=` 从「`GALBOX_TRANS` 才发」改成
  「**默认发**，`GALBOX_NOTRANS` 才硬切」；`GALBOX_TRANS` 保留兼容（显式打开仍然是开）。
- `native/Host/test_m2h.cpp`：REALSCN 的转场位改成 `GALBOX_NOTRANS ? 11111110 : 111111110`。
- `tests/native.test.py`：M19 静态断言同步成 `GALBOX_NOTRANS` 三元式。

### J.4 改完的实测

| 项 | 结果 |
| --- | --- |
| `M2H_COLLECT_ALL=1 bash tools/build_tjs2_test.sh`（默认，转场开） | **89 场景 / 0 未过**，exit 0 |
| `GALBOX_NOTRANS=1 tools/m2h_case.sh REALSCN` | PASS，`probeValue` 回落到 11111110（硬切对照仍然可用） |
| `python3 tests/native.test.py` | 1594 / 0 |
| `python3 tests/ci.test.py` | 59 / 0 |
| `python3 tools/verify_native.py` | 53 / 0 |
| `bash tools/reverify.sh quick` | 23 / 0；`check_frames` **89 / 0**；`selftest` **13 / 0** |

### J.5 仍然不做的

转场只做「按时长渐变」，不做 KAGEX 的 `trans=universal/crossfade` 各方法差异
（`trans=` 名会原样传下去，但宿主按统一淡入淡出处理）。真机上观感够用；要逐方法复刻
属于观感打磨，不影响「真跑」判定。

---

## 附录 K · M298：让系统认领 `.xp3`（「文件里点开 → 用 GalBox 打开」）

### K.1 症状与旧解释的缺口

之前的真机截图里有三种表现：`data.xp3`（2.31 GB）在「文件」里**是灰的**、选不了；
`.zip` 能打勾但点「打开」没反应；纯文件夹模式能进去、但目录里的东西全灰。

M191–M193 把「选文件夹」那条路修通了（延一个 runloop 再弹、改 `asCopy: true`），
但**从来没有声明过 App 认识 `.xp3`**：`Info.plist` 里既没有 `UTImportedTypeDeclarations`，
也没有 `CFBundleDocumentTypes`，`AppDelegate` 也没有 `open url` 入口。于是：

- 系统层面：`.xp3` 没有任何 App 认领 ⇒「打开方式」里不会出现 GalBox，双击/长按「共享」都没落点；
- 选择器层面：文件模式只给 `.item`，方向是对的（任何文件都能选），但 provider 侧对
  「没有 App 认领 + 体积巨大」的文件会给灰 —— 这条**只在真机上能确认**，本机只能保证声明齐了。

### K.2 改了什么

| 位置 | 改动 |
| --- | --- |
| `ios-native/GalBoxNative/Info.plist` | 新增 `UTImportedTypeDeclarations`：`com.galbox.xp3`，`public.filename-extension = xp3`，`UTTypeConformsTo = public.data`；新增 `CFBundleDocumentTypes`：`.xp3`（role `Viewer`，rank `Owner`）与 `public.zip-archive`（rank `Alternate`） |
| `LibraryViewController.swift` | `extension UTType { static let galboxXp3 = UTType(importedAs: "com.galbox.xp3") }`，标识符与 plist **必须一致**（用 `UTType(filenameExtension:)` 查不到自定义类型，返回 nil）；`GalBoxFileTypes.importable` 把 `.xp3` 排在最前、保留 `.item` 兜底；选择器文件模式改用这个集合，文件夹模式仍然纯 `.folder` |
| `LibraryViewController.swift` | `didPickDocumentsAt` 拆成 `importPicked(_:)`，外部打开复用同一条导入路径；外部 URL 走 `startAccessingSecurityScopedResource()`，**scope 持有到异步拷贝结束**（放函数出口就释放会读不到文件） |
| `LibraryViewController.swift` | `GalBoxExternalOpen`：冷启动时 URL 存 pending，`viewDidAppear` 取走；热启动靠通知 |
| `AppDelegate.swift` | `application(_:open:options:)` + 冷启动从 `launchOptions[.url]` 取 |

### K.3 判据（11 条，全部静态）

`tests/ci.test.py` 新增第 7 组，逐条钉住上面这些点：plist 能解析、声明了 `com.galbox.xp3`、
带 `xp3` 扩展名、挂在 `public.data`、`CFBundleDocumentTypes` 认领了它且 role 是 `Viewer`、
Swift 用 `importedAs` 且标识符一致、选择器用 `GalBoxFileTypes.importable`、
security scope 的 `stop` 位置在异步块之后、AppDelegate 有 `open url` 入口与冷启动取值。

**反例证明（这轮真跑过）**：把 plist 里两组声明删掉、把 `importedAs` 换成
`filenameExtension`、把 `open url` 那个方法改名，`ci.test.py` 立刻
`52 PASS / 4 FAIL`（正好对应四处），exit 1；恢复后回到 `59 PASS / 0 FAIL`。

> 造反例时踩到一个自己的坑：第一版反例是用正则删 plist，结果把 XML 删坏了 ——
> 解析失败会让后面几条断言被**静默跳过**（总数从 59 掉到 55，却只报 2 FAIL）。
> 已改成「解析失败就把这条链上的判断一次性判红」，避免再出现「少了检查却看不出来」。

### K.4 编译证据（macOS runner，补上了「Swift 没编过」这个洞）

本机没有 Xcode／iOS SDK，但仓库的 GitHub Actions 在**每次 push 时**都会在 macOS runner 上
`xcodebuild archive` 并 ad-hoc 签名出 ipa。M298 这次直接用了它：

| 项 | 结果 |
| --- | --- |
| 运行 | `build-native-ipa.yml`，commit `eb4edc3`（M298），**completed / success** |
| macOS 侧步骤 | 工具链体检 → XP3 夹具 → C++ 内核自检 → TJS2 交叉编译 → **原生工程静态校验** → **xcodebuild archive** 全部 success |
| 产物 | `GalBoxNative-unsigned.ipa`（1,818,439 B，sha256 `61554841…d09eb8`）、`GalBoxNative-adhoc.ipa`（1,840,314 B，sha256 `f3b0ec9d…a640e`） |
| `tools/verify_ipa.py` | **15 PASS / 0 FAIL**（bundle id / Mach-O arm64 / 非空壳 / 隐私清单 / 内置 xp3 / 零 WebView） |
| ipa 内 Info.plist | `GalBoxBuild=eb4edc3`、`UTImportedTypeDeclarations=['com.galbox.xp3']`、`CFBundleDocumentTypes=['GalBox 游戏包（XP3）','GalBox 导入包（ZIP）']`、`MinimumOSVersion=15.0` |

也就是说：**Swift 改动在 arm64 上真的编过了，声明也真的进了 ipa 的 Info.plist** ——
这两条不再是「只在静态断言里成立」。

### K.5 仍然没验证的（真机）

- 「`.xp3` 在选择器里不再灰」「文件里点开 → 用 GalBox 打开真的落到导入流程」这两条
  **必须上真机**才算成立；本机能给的最强证据是 ipa 里的声明 + 编译通过。
- 原位读取的**创建入口**在 M298 当时还没有（`makeBookmark` 是死代码），已由 **M299** 补上：
  两条路都摆进菜单，「拷进 App」仍是其中之一，默认不再强制整包拷。见附录 L。
- 已声明的扩展名只有 `xp3`；`.ks`/`.tjs`/`.xp3` 之外的散装文件仍靠 `.item` 兜底。

---

## 附录 L · M299：2.31 GB 的包不该整包拷（原位连接）

### L.1 缺的到底是什么

`LinkedPackage` / `PackageBookmarks`（`makeBookmark(url:timeout:)` / `resolve` / `add` / `remove`）、
`reload()` 里的 `.bookmark` 行、`didSelectRow` 的 `.bookmark` 分支（解析 → `startAccessing`
→ `PackageProbe.playableRoot` 探测 → 不可读就 `offerCopy` 走 `runCopy`）——**读的一侧全都在**。

缺的只有**写的一侧**：`PackageBookmarks.makeBookmark` **零调用点**，是死代码；
`importPackage()` 的 action sheet 只有「选文件夹 / 选 .xp3 .zip」两项，
两者最后都落到 `asCopy: true`。也就是说：不管包多大，系统都会先整包拷进容器。
2.31 GB 的 `data.xp3` 在网盘位置基本等于必然失败（先下载再拷，中途断就白等）。

### L.2 改了什么

| 位置 | 改动 |
| --- | --- |
| `importPackage()` | action sheet 从 2 项变 4 项：文件夹 ×（原位 / 拷贝）、`.xp3`·`.zip` ×（原位 / 拷贝），文案里直接写「不拷贝」「适合大包」 |
| `presentPicker(folders:inPlace:)` → `showSystemPicker(folders:inPlace:)` | `asCopy: !inPlace`：原位模式必须 `false`，拿到的才是原始 URL（带 security scope） |
| 新增 `linkPicked(_:)` | 对每个 URL：`startAccessing` → 判目录/引擎 → `makeBookmark` → `PackageBookmarks.add(LinkedPackage(...))` → `stopAccessing`；**一个字节都不拷** |
| `pendingInPlace` | delegate 回调拿不到模式，弹选择器时记下来，`didPickDocumentsAt` 据此分流 `linkPicked` / `importPicked` |
| `documentPickerWasCancelled` | 原位模式被系统 `cancelled`（网盘/别的 App 容器最常见）时弹「这个位置不支持原地打开 / 换成拷进 App」—— 不再「点了没反应」 |
| 提示页文案 | 按模式改写：原位说「文件别挪走、别改名」，拷贝说「系统会先整包拷」 |

> 顺手抓到一条 M298 就带进来的真缺陷：界面文案里混着 Markdown 强调符号——
> 「在目录\*\*里面\*\*点」这种会**原样**显示给玩家（`**` 在 UILabel 里不是语法）。
> 这轮改成纯中文，并加判据第 9 条：用正则扫 Swift 里的字符串字面量，
> 出现 `**` 就判红（反例实测 `64 PASS / 1 FAIL`，恢复后 `65 PASS / 0 FAIL`）。

### L.3 判据（静态 5 条 + 反例）

`tests/ci.test.py` 新增第 8 组：（1）`asCopy: !inPlace` 存在；（2）`linkPicked` 里**真的**建了书签并写进书签库；
（3）4 个入口文案里原位/拷贝各出现；（4）`startAccessing` 在 `add` 之前（顺序反了会拿到无效书签）；
（5）cancelled 分支有可操作提示。`native.test.py` 原来钉死的 `asCopy: false` 改成 `asCopy: !inPlace`
（否则「加拷贝路」会被旧断言判红——那正是这次必须改的）。

**反例**：把 `PackageBookmarks.shared.add(LinkedPackage(` 改成不写库（只 new 一个对象丢掉），
`ci.test.py` 立刻 `62 PASS / 2 FAIL`（建书签 / 顺序两条），exit 1；恢复后 `64 PASS / 0 FAIL`。
第 9 条（文案里的 `**`）同样造过反例：塞回 `**不拷贝**` 就 `64 PASS / 1 FAIL`。
最终 `native.test.py` **1,594 / 0**、`ci.test.py` **65 / 0**。

### L.3b 编译证据（macOS runner）

| 项 | 结果 |
| --- | --- |
| 运行 | `build-native-ipa.yml`，commit `45bc65b`（M299），**completed / success**（run 49119844551，Linux + macOS 两个 job 全绿） |
| macOS 步骤 | 工具链体检 → XP3 夹具 → C++ 内核自检 → ImageIO WebP → TJS2 宿主 → iOS arm64 交叉编译 → 音频交叉编译 → 原生工程静态校验 → CI 出包自检 → **`xcodebuild archive`** 全 success |
| 产物 | `GalBoxNative-unsigned.ipa` 1,823,043 B（sha256 `01203339…cbcbde`）、`GalBoxNative-adhoc.ipa` 1,844,725 B（sha256 `c195848d…f9d364`） |
| `tools/verify_ipa.py` | **15 PASS / 0 FAIL** |
| ipa 内 Info.plist | `GalBoxBuild=45bc65b`、`UTImportedTypeDeclarations=['com.galbox.xp3']`、两条 `CFBundleDocumentTypes`、`MinimumOSVersion=15.0` |
| 原位文案真的进了二进制 | `原位连接（不拷贝）` / `原地读取（不拷贝）` / `这个位置不支持原地打开` / `这条路不拷贝` / `在目录里面点` 五条都在 Mach-O 里 |

> 二进制里搜 `**` 会命中 442 处，但逐处看都是指令字节（`0x2A2A`），**不是**文案 ——
> 也就是说「文案里没有 Markdown」这条在打出来的包里也成立。

### L.4 这轮**没有**验证的

- 能不能真的在原地读出 2.31 GB 的 `data.xp3` —— **必须真机**（provider 是不是给 scope、
  网盘占位文件是不是可读，本机没有 iOS 设备/SDK）。
- 「原位被拒 → 提示 → 用户改用拷贝」这条人机闭环，同样只在代码层面成立。
- 列表里 `P3` 那条：书签失效（文件被挪走）后的提示文案未实测。
- 真机 ipa 这次只证明「Swift 编过 + 字符串进了二进制」（`GalBoxBuild` / 五条原位文案都在 Mach-O 里），
  不能证明「点开真的读到原位置」。
