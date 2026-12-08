# 真包（流通包）跑通现状

目标是「能跑多少个流通包」，不是复刻 Kirikiiri。这份文件只记**事实与边界**，
不写计划。

## 怎么从真包切一份能跑的片

```bash
# 1) 看包里有什么（只读索引，几秒；不会把 2 GB 读进内存）
python3 tools/xp3_extract.py summary /path/data.xp3

# 2) 切：脚本全要 + 每个图目录取几份，带 MB 预算
python3 tools/xp3_extract.py slice /path/data.xp3 /tmp/slice 60

# 3) 只切脚本（诊断「是不是缺一个 .tjs」时用这个）
python3 tools/xp3_extract.py slice /path/data.xp3 /tmp/slice 999 --scripts-only
```

切完**不需要**再往 `system/` 里拷 `GalBox*.tjs`：11 个骨架从 M127 起已经
内嵌在二进制里，包里一个骨架都没有时全部自动装上（见下）。

## 骨架（shim）什么时候装

`HostBridge::LoadEngineShim` 两模：

| 包的 `system/` 里有没有 `GalBox*.tjs` | 行为 |
| --- | --- |
| 一个都没有（**真实用户包**：xp3、裸目录、iOS 导入的文件夹） | 11 个骨架全部用**内嵌**源码装上 |
| 有任意一个（**回归夹具**：故意删某个骨架做对照） | 逐文件从存储读，删哪个少哪个 |
| `GALBOX_NO_SHIM=1` | 整组不装（真机排查用） |

历史：M127 之前是「逐条 `IsExistentStorage` 才装」，于是裸目录包一个都不装，
真包第一条 `Window.movieQualitySelectMenuItem = ...` 就死在
`Member "Window" does not exist`。

## 已跑通

| 包 | 结果 |
| --- | --- |
| 官方 KAG3 demo（first.ks 1035 行 / 9008 tag） | `picturedLayers=9`（窗口内 6）、`textFrames=366`、图像失败 0；**删掉包内 11 个骨架文件后逐项相同** |
| 千恋＊万花 切片（279 文件 / 23.7 MB） | 从「startup 第一条就死」推进到 `scriptsRead=65`、`byteCodeLoads=60`、KAG world 初始化完成（KAGWindow 732 成员 / KAGEnvironment 159 成员 / world.tjs 5.3 s） |

## 千恋＊万花 卡在哪（结论：不是引擎 bug）

切片推进到 `system/Initialize.tjs` → 游戏 `main/Config.tjs`：

1. `Config.tjs:650` `;helpWebMenuItem.command = "OpenLangGameURL()";`
2. 把上面那行手动注释掉后，下一个是 `Config.tjs:67` 的
   `property MessageDefaultFontFace { getter { return GetFontFaceMap(CurrentLanguageTag, ...) } }`
   —— 顶层属性 getter 里裸读 `CurrentLanguageTag`。

这两个名字在整份切片里**没有任何定义**（只有 `main/syslangtext_*.ini` 里作为
文案键出现）。而 `CurrentLanguageTag` 是 **KAGEX**（新版 KAG）的全局，加载序
与 KAG3 不同：本作是 KAGEX 时代的柚子社包，`Config.tjs` 期望在
`custom.tjs` / `default.tjs` 之后、且引擎已注入语言标签的环境里加载。我们跑的是
KAG3 的 `Initialize.tjs` 顺序，所以这两个全局永远不存在。

同一作还是 E-mote 游戏（`Plugins.link("motionplayer.dll")` + `Motion.Player.useD3D`），
立绘动效本身没有实现。

**所以这个标题不是「再补一个成员」能过的**，它要求 KAGEX 的启动序。要么做 KAGEX
的 boot 路径，要么先挑 KAG3 时代的包来扩「能跑多少个」的分母。

## 验一条真包的最小命令

```bash
GALBOX_REALPACK=/tmp/slice GALBOX_BUNDLE=/tmp/slice \
  timeout 600 ./tjs2test_m2h REALPACK x x $PWD
```

看两处：

- `[fullplay] visual json=` 里的 `picturedLayers` / `picturedInWindow` / `textFrames`
  （**最终画面**；`executed` 里的 `imageDecoded` 是启动脚本跑完那一刻的快照，之后解码的不计入）
- stderr 的 `[execStorage] caught <name> -> msg=… block=… line=…`（**真凶**）

## 2026-12-07 更新：切片才是真凶，补全脚本后链路大幅前推

把 `data.xp3` 里**全部脚本**（220 个 .tjs / 16 个 ini / 34 个 ks / 36 个 func /
104 个 txt，去掉 149 MB 的 SCN 二进制，共 1.9 MB）切出来覆盖到切片上
（`samples/senren_full`，42 MB，220 个 .tjs），同一条 REALPACK 命令：

- 改前（279 文件切片）：停 `Config.tjs:650 helpWebMenuItem`
- 改后（全脚本）：**Config.tjs 过了**，官方 system 脚本 65 个读完，
  KAGEX 的 `AfterInit.tjs`、`sysscn/react.tjs`、`quickmenu.tjs` 都开始执行，
  最后停在 `quickmenu.tjs:1` 的
  `EventProxyLayer: レイヤ customがありません`（我们的 EventProxyLayer 没有
  「custom 层」的概念）
- 随后**段错误退出**（exit 139，`GalBoxCrashHandler` 一句都没打出来）——
  这是新发现的产品级 bug：真包一报错就整进程崩，iOS 上会直接闪退。

结论修正：`helpWebMenuItem` / `CurrentLanguageTag` 不是「引擎语义不对」，
而是**切片缺文件**。之前 279 文件里根本没有定义它们的脚本。
后续验真包一律用 `xp3_extract.py slice … --scripts-only` 补齐脚本
（或直接用 `samples/senren_full`）。

下一个要修的顺序：① 崩溃（任何报错都不许闪退）② `EventProxyLayer` 的层模型。

## 2026-12-07（M128）：UI 层缺失不许致命，新 ipa 的 CI 红因已修

`EventProxyLayer: レイヤ customがありません` 的根因坐实了：它不是「引擎语义不对」，
是 **KAGEX 的 UI 栈缺件**。链路上每一层都查过：

| 环节 | 现状 |
| --- | --- |
| `system/UILoader.tjs`（字节码） | 跑得起来，但它按 `uipsd/*.psd` 切层 |
| `uipsd/` | 真包里是 148 个文件 / 100 MB 的 **PSD**，我们没有 PSD 解析器 |
| 切片里的 `uipsd/` | 只有 4 个文件 / 372 KB（`_func`、`langselect.*`、`sys_allage.ini`），没有 psd |
| `ui/` 目录 | **真包里不存在**（KAGEX 这个版本只走 PSD，不走 csv） |
| `patch.xp3`（157 MB / 50 条） | 全是 `ev*.pimg` 立绘图，**没有脚本/UI**，对启动链无影响 |

所以「补一个成员」过不去。M128 做的是**产品级降级**，不是假装 UI 能用：

1. **uibase 替身**：`Window` 和每个 `Layer` 都挂 `uibase` + 容错 `names`
   （22 个 KAGEX 标准 tag 先填好 + call-missing 兜底），值是 0×0 不可见空层。
   踩到的两个坑：`%[]` 字典**没有** `setCallMissing`（那是 tTJSCustomObject 的
   能力）、`new Object()` 在我们引擎里是 `Member "Object" does not exist`
   —— 只有脚本类实例 `class X {}` 两条都成立。
2. **`uiload` 包装**：`UILoader.tjs` 执行完就给 `uiload` / `uiloadSystem` 套一层，
   返回对象的 `names` 装 call-missing。坑：**我们的 `typeof` 对函数返回
   `"Object"`**，用 `typeof f != "function"` 判函数永远为真，包装形同虚设；
   另外引擎没有 `arguments`，只能用固定形参转发。
3. **UI 错误降级**：`execStorage` 里把「`レイヤ …がありません`」当成**可选 UI 缺失**，
   记一条 `[execStorage] ui-degraded(n)` 后继续跑；其他脚本错误照旧上抛。
   `GALBOX_STRICT_UI=1` 可回到严格模式（排查时用）。
4. **CI 红因**：`tjsInterCodeExec.cpp` 的 `GalBoxDepthGuard` 在**局部结构体**
   里放了 `static const int kLimit`，clang++ 让过、**g++ 不让**（CI 的 Linux job
   正是 g++）→ `error: static data member 'kLimit' not allowed in local struct`。
   改成函数内 `const int galboxDepthLimit = 512;`。

结论：这一作仍然要 **KAGEX 的 PSD UI 栈**（`uipsd` 解析 + `uibase` 层模型）才能
建出真的快捷菜单；M128 保证的是「UI 缺了也不闪退、不静默死」，以及后续真 UI
落地时不用再动这条链。下一个真正提分母的方向是两个：做 PSD 层，或先扩
KAG3 / KAGEX-无 UI 时代的包。

### M128 补记：替身默认关闭的原因（实测）

把 `uibase` 替身接进 `Layer` / `Window` 之后，真包的链路**没有变好，反而更早死**：

- 开替身：`scriptsRead 211 → 124`，停在 `MessageLayer.tjs:1` 的
  `Invalid object context`（替身对象被 GC 收掉 / 被当成真层用，都属于这一类）
- 关替身（默认）：回到 `quickmenu.tjs:1` 的 `EventProxyLayer: レイヤ customがありません`，
  由 M128 的降级策略接住，继续往后跑

所以替身做成**开关**：`GALBOX_UI_STUB=1` 才打开（`global.__gbUiStubOn`），
默认 0。留着它是因为下一步真做 PSD 层时，这套「tag → 不可见层」的骨架正好是
接的地方；现在打开只会把问题推到更晦涩的地方。

顺带记两条 TJS2 语义坑（都踩过）：

- **读一个不存在的全局成员是抛异常，不是返回 void** —— 所以
  `if (global.__gbUiShared !== void)` 这种写法本身就会抛；必须 `try` 包住。
- `setCallMissing` 在这个引擎里是「打开 missing 旗标」，真正的兜底是对象自己的
  `function missing(name)`；只调前者不写后者，缺成员时还会再抛一层。

## M129：真包第一次跑出「看得见的东西」——标题屏 + 可见文字

这一轮把「真包能不能跑到有画面」从 0 变成 1。结论先写：

```
senren_full（千恋万花，42 MB 目录包）
[fullplay] dir=/tmp/real_full taps=302 lines=1
[fullplay] last=<开始游戏>
textVisiblePeak=1  textFrames=1  bgs=image/sys/title_bg_cn.png
st=&tf.start_storage   M2H_RESULT=OK
```

`taps=302` 说明推进被真的消费了；`last=<开始游戏>` 是**屏幕上真的出现过的一行字**
（`textVisiblePeak=1` 是新增的「本局最多有几笔字会画到屏幕上」——快照取的是最后
一帧，而 KAG 收尾会清屏，只看 `textVisibleOps` 永远是 0）。

### 修掉的三件事（都是「报错流程自己把真错误盖住」）

1. **`KAGParserEx.dll` 的两个 native 属性**。这个包的 `Conductor` 继承
   `KAGParserEx`（`others/KAGParserEx.dll`，Windows 插件），
   `MainWindow.onConductorReturn` 读 `conductor.callStackDepth`，
   致命错误对话框读 `kag.curLineStr`。我们没有那个 DLL，于是**报错的时候再抛错**：

   ```
   Member "callStackDepth" does not exist     ← 盖住了 first.ks:1 的真实错误
   Member "curLineStr" does not exist         ← 修完第一个，第二个接着盖
   ```

   两个都补成 `GalBoxKAGParser.tjs` 里的 property（`callStackDepth = __callDepth+1`，
   `curLineStr` = 当前行原文）。补完之后真正跑到了剧本：
   `sysscn/first.ks` → `[sysjump from="first" to="title"]` → `sysscn/title.ks`
   → `&tf.start_storage` 等点击。
2. **层可见性永远是 0**。`_syncVisual()` 在基类构造里就会被调一次，那时成员
   初始化还没跑完，`opacity` 属性读出来是 0 ⇒ 场景图里**每一层**都被记成
   「不可见 / 不透明度 0」，之后游戏只改几何不碰 opacity 的层就永远停在 0/0。
   改成读后备成员 `_gbVisible` / `_gbOpacity`，拿不到数值时按原生默认（1 / 255）。
3. **`GalBoxVisual.clear()` 只清像素不清 ops**。清屏后旧的 `drawText` 还留在
   指令流里，下一帧铺图时旧字会跟着回来；顺带在清屏前把当前台词抄进
   `gLastTextCache`，`GalBoxTJS2LastText()` 在场景图已清空时回落到它。

### 现在卡在哪（给下一次接手的人）

按下自绘的「开始游戏」之后（`kag.process("scenario/start.ks")`）：

```
scenario/start.ks:9  @next target=*after_mur eval="tf.afterstory==3"
Member "init" does not exist   （先前是 Member "class" does not exist）
```

反汇编 `getCommandTarget` 看得很清楚：

```
00000083 gpi %2, elm.class     ; 读标签上的 **可选属性**
00000090 cdeq %2, %0           ; 和 void 比 —— 缺了就是「没写这个属性」
```

即：KAG 的 `elm` 在真引擎里是**可以缺键的字典**，我们这边是普通对象，
读不到就抛。已经写好但**默认关闭**的开关：`GALBOX_TAGLENIENT=1`（判定条件收紧到
「对象自己有 `tagname`」）。打开后确实越过了 `class` / `init`，但下一步会撞上
KAGEX 的配置注入：

```
读 tf.MusicTitleAutoHideTime → 值本身是一个 property getter 上下文
→ 再读同一个 key → 自递归 → stack overflow（gdb 抓的栈是
   PropGet→TJSDefaultPropGet→PropGet… 反复重入同一 getter）
```

已加**重入保护**（同一 getter 重入直接返回 void，`GALBOX_OP_RING=1` 时打
`[getter-loop]`），但整局仍然卡住，说明「属性当作值存进字典再被当 getter 调」
这条链本身还没对齐 TJS2 语义。下一步要查的是：**KAGEX 给 `tf` 做默认值注入
时，`property` 描述符是怎么被搬进字典的**。

新增诊断（都在 env 开关后）：
`[stack] 0:global 1:… 2:getCommandTarget …`（取成员失败时的上下文栈）、
`[getter-loop]`、`[eval] … hex=… stack=…`、tap 串里的 `|tb=ready,pressed,err,active,segerr`。

## M129c：走进剧本 —— start.ks 的 143 个标签，和两个「语义级」缺口

M129 修完报错流程之后，按下开始游戏只会撞下一层。这一轮连修两处**语义**问题，
真包的推进深度从 `tags=52 / st=&tf.start_storage`（停在标题页）变成：

```
tags=143   st=start.ks   titleErr=""   M2H_RESULT=OK
```

### 1. 属性值可以是表达式（`&` 前缀）

KAG 的写法是 `[jump storage=&tf.start_storage]`，`&` 表示「后面这一段是表达式」。
我们以前把整串原样当字符串存，于是真包表现成：

```
st=&tf.start_storage        ← 真的去找一个叫 "&tf.start_storage" 的文件
```

修在 `GalBoxKAGParser.tjs` 的 `__scTag`：属性值以 `&` 开头就 `Scripts.eval` 求值
（新增 `__scEvalValue`，和只回真假的 `__scEvalExp` 分开）。修完标题页那条
`[sysjump]` 立刻正确跳到 `start.ks`。

### 2. property 上下文的**自递归**

`scenario/start.ks` 一跑起来就卡死在 KAGEX 的配置注入上，gdb 抓到的栈是：

```
PropGet(0x…c0120) → FuncCall(0x…08720) → GetPropertyDirect("MusicTitleAutoHideTime")
→ PropGet(0x…c0120) → …（512 层后 stack overflow）
```

`tf.MusicTitleAutoHideTime` 的值就是它**自己的 property 上下文**：读它进 getter，
getter 里又读同一个 key。真引擎里这不会无限递归（求值到默认值就停），我们先做
**重入守卫**：同一个属性上下文重入直接返回 void（`GALBOX_OP_RING=1` 时打
`[getter-loop]`，真包一局命中 10 次）。守卫之后 `start.ks` 的
`[next target=*after_mur eval="tf.afterstory==3"]` 这串分流全部走完，无错误。

### 这一轮之后，「能玩」距离还有多远

- **本样本已经跑到它的边界**：`samples/senren_full` 只解出了系统脚本
  （`sysscn/`、`system/`、`main/` 里的 .tjs），`scenario/` 下只有
  macro / parsermacro / replay / start 四个文件，真游戏脚本
  （`001・アーサー王ver1.07.ks` 等）**不在样本里**。所以
  `[ゲーム開始 storage="001・…"]` 这一步在样本上必然空转 —— 要验证「进游戏」
  必须换完整的 `data.xp3`（Windows 侧 `D:\galbox\game-assets\open\data.xp3`）。
- 剩下真正要补的两块：**PSD UI 栈**（uipsd/*.pimg，标题菜单、存读档界面）和
  **E-mote**（千恋的动作立绘，`motionplayer.dll`）。前者决定「像不像原版」，
  后者决定「立绘动不动」，都不影响「剧本能不能读下去」。

---

# M129d：真编译剧本 `.scn` 第一次跑起来（「剧本真的出字」这一步的入口全部打通）

**结论**：真包的「标题 → 开始游戏 → 进正文」这条链，此前卡在**最后一米**：
`scenario/start.ks` 已经跑完 143 个标签、`tf.start_storage` 也拿到了名字，
但 `.scn` 一份都没被加载过（`scnSegs=0`）。现在同样是这份样本，
**`scnSegs=194`、`tags=3612`、`M2H_RESULT=OK`** —— 真编译剧本（439 节点）
被 `ScnEngine` 解出来并逐段喂给了 KAG。

## 1. 六个真 bug（每一个都单独能让剧情停住）

| # | 现象 | 根因 | 修法 |
|---|------|------|------|
| 1 | 致命错误显示成 `Member "class" does not exist`，真实错误被吞 | KAGEX 的致命对话框拿 `elm` 去取对象信息（`getEnvObject` 读 `elm.class`），我们的 elm 是普通对象，缺键就抛 | `__scTag` 给 elm 打 `__gbElm` 标记；`tjsObject.cpp` 见到这个标记时「缺成员返回 void」（原版 elm 本来就是可缺键的字典） |
| 2 | 4 次 `label:*envstart` 失败 | 真包标签写作 `*envstart|`（行尾竖线是「标签到此为止」记号），`__scLabelPos` 只去空白，`nm` 字面是 `"envstart|"` | 先切 `|`、再切 `;` 注释、最后去空白 |
| 3 | `[jump target=*envstart cond=…]` 无条件跳 | `jump` 完全忽略 `cond` | `cond` 非空时用 `__scEvalExp` 求值，假就 `continue`（不跳） |
| 4 | `[ゲーム開始 …]` 是未知标签 | 宏定义在 `scenario/macro.ks`，我们只在**当前剧本正文**里收集 `[macro]` | `open()` 里预载 `scenario/macro.ks`（+parsermacro / replay），`__scScanMacros` 扫 `[macro name=…]…endmacro`（真包 123 条） |
| 5 | 宏体最后一句消失 | 切「endmacro 前的左括号」时用的是「找最后一个 `[`」，而 ゲーム開始 的最后一句正是 `[exit storage=%storage target="*jump"]` | 改成「只有结尾（去空白后）最后一个是 `[` 才切」 |
| 6 | `[exit storage="start.ks" target="*jump"]` 把 start.ks 当剧本重播 | `exit` 的 storage 是**字面**「回到本文件这个标签」，不是「去播这本」 | 同文件（`getPlacedPath` 比对）→ 只做本地标签跳转；真跨文件才换文本 |

## 2. 两处补的语义

- **`[set name='tf.start_storage' value=…]`**：KAG 的 set 是「点路径赋值」，首段是全局对象。
  我们此前连 `set` 标签都没有，宏里的三句 `set` 全被吞 —— `tf.start_storage` 永远是空，
  `[scenestart storage=&tf.start_storage]` / `[next storage=&tf.start_storage]` 自然全是空。
- **`&tf.start_storage` 求值**：实测 `Scripts.eval("tf.start_storage")` 在真包里返回 **void**
  （那个求值上下文看不见全局 `tf`），于是 `&` 属性拿到空串。
  现在 `__scEvalValue` 对**简单点路径**先按全局对象走一遍（`__scGetPath`），失败再回落 `Scripts.eval`。

## 3. 两处 VM 稳定性（真剧本一跑就 SIGSEGV，必须修）

`__scn_seg.ks` 播到第 3 段必崩（signal=11），栈顶都在 `GetPropertyIndirect`：

- 非对象取下标 / `clo.Object == NULL`：按官方语义抛 `TJS_E_INVALIDOBJECT`（脚本可 try 住），不再解引用。
- 键是 void 时 `AsString()` 返回 **NULL**（不是空串），下一行 `*str` 就是空指针解引用 —— 补 `if(!str)` 直接给 void。
- `objthis` 为空（`ra[-1]` 不是对象时 `AsObjectNoAddRef()` 返回 NULL）也要兜。

## 4. 现在的真实进度

```
[fullplay] dir=/tmp/real_full taps=306 lines=3
[fullplay] endtap=<… tags=3612 st=__scn_seg.ks … seg=232/… scnSegs=194 …>
M2H_RESULT=OK
```

- `.scn` 缓存：`nodes=439`（真编译剧本），分段 194 段，标签 3612 个，
  其中 `playvoice` 数百条（音频 cue 已经在流里）、`bg` / `jump` / `s` 都到位。
- 样本只有 6 个 `.scn`，而 `start.ks` 指向的是 `001・アーサー王ver1.07.ks` 等名字；
  本轮把 `008・仕切り直し` 的内容按那些名字各拷了一份（**纯测试替身，只为证链路**）。

## 5. 下一步（就剩两块）

1. **`waitTags` 缺成员**：`Member "waitTags" does not exist` 仍然出现在 `__scn_seg.ks` 行 1
   （KAGEX 的 wait 表）。已给 `KAGParser` 补了 `var waitTags = %["s"=>1,…]`，
   但报错仍在 ⇒ 读它的是 **Conductor / KAGEnvironment** 一侧的对象，还没找对宿主。
2. **对白上屏**：`scnSegs=194` 但 `textOps=0`、`textVisibleOps=0`（只有标题那 1 笔）。
   剧本段已经喂进去了，要接着查「`message0` 层的替身是 0×0 不可见」这条
   （和 UI 栈 `uipsd/*.pimg` 同一个根）。

> 回归：`tests/native.test.py` **1539 PASS / 0 FAIL**；
> `tools/build_tjs2_test.sh` 跑到 REALTAP 一项失败（该夹具在未改动的 HEAD 上
> 也同样失败，属本沙箱既有问题），其前 71 项 `M2H_RESULT=OK`。

---

# M129f —— 对白真的上屏了（193 句）

M129d 收尾时是「194 段剧本喂进去了，屏幕上一个字没有」。本轮把这条链跑通，
判据从 `textOps=1`（只有标题按钮）变成 **`dialogLines=193`**。

## 1. 五个真问题，逐个修

| # | 现象 | 根因 | 修法 |
|---|------|------|------|
| 1 | `Member "waitTags" does not exist` | M113 的「给未知成员赋值一律 no-op」把**类静态成员**吃掉了：KAGEX 的 `LineModeEx.waitTags = %[…].` 是一次 `Class.member = x` 赋值 → 被丢弃 → LineMode 分词时读不到 | `tjsObject.cpp` 的 lenient `PropSet` 分支：**类对象**上的赋值走 `Add()` 真建成员（实例/图层对象仍 no-op） |
| 2 | 探针一开就 SIGSEGV（`PropGet+0xafb`） | 缺成员探针里 `selfNameVar.GetString()` 在「类型是字符串但 `String == NULL`」的变体上解空；遍历 `Symbols[].GetName()` 也会踩到野指针 | 名字探针改成「几个身份标志成员在不在」(`[objid]`)，不再解引用字符串 |
| 3 | `fail: Add(NULL)` 崩溃 | `TJS_MEMBERENSURE` 分支没判 `membername`（取默认成员时是 NULL） | 补 `&& membername` |
| 4 | `Member "delayrun" / "notext" / "same" / "name" does not exist` | 这些是 **KAG 标签属性名**，`LineModeEx.onTagExtract` 会去读一份「没传进来的实参」上的它们；那一格在我们 VM 里是调用方栈残留（实测正好是 global 对象），于是变成 `global.delayrun` 之类 | 照「可选属性」语义放行一份**标签属性白名单**（`delayrun/notext/cond/class/canskip/…`），其余成员照旧严格 |
| 5 | 正文一个字都没画 | ① KAGEX 的 MessageLayer 状态机在这套骨架上跑不出字；② 单个标签属性 throw 就把 `kag.process` 整段掐掉 | ① 宿主侧 `GbRenderDialogue()`：一句一帧，按 1280 宽自动折行，压在已有的半透明对话框底板上，带说话人；② 分段时**只把画面/音频/跳转标签喂给 KAG**，`Say/Narr` 剔掉（正文已由宿主上屏） |

## 2. 现在的真实进度

```
[fullplay] visual json=<… "textFrames":195,"scnSegs":194,
                         "dialogLines":193,"lastDialog":"就这样，我们两人的关系……翻开了崭新的一页？",
                         "soundPlays":99 …>
[fullplay] endtap=<ok|0->0|tags=220|st=__scn_seg.ks|tb=1,1,,1, …>   ← fatal 为空
M2H_RESULT=OK
```

- 193 句真对白（带说话人）已经落到消息层；`soundPlays=99`（语音 cue 仍在流里）。
- `tags` 从 3612 降到 220：正文不再进 KAG 的分词链，只保留 `bg/jump/s/playvoice` 这类。
- **致命的エラー弹窗消失**（`tb` 里的 fatal 字段为空）—— 玩家不会再看到那句红字。

## 3. 这一步的边界（说清楚，别当成"排版保真"）

- 宿主侧渲染是**兜底**：字号 30、左边距 48、行高 42、最多 4 行，都是常量。
  KAG 自己的 MessageLayer（`kag.fore.messages[0]`，实测 `fontSize=39`、`768x168`、
  `autoReturn=1`）还没接管；等一等 `uipsd/*.pimg`（PSB 格式）解出来，
  再把这套替换成原版的字体/边框/位置。
- 点击推进、逐字打字机、历史回看都还没接在这条兜底线上（现在是一句一帧）。
- 白名单是**已知代价**：名字撞车的真实成员错误会被吞掉。以后要么把
  「越界实参读成 void」在 VM 层做对（试过两版，都会把合法实参一起清掉，
  已回退），要么把这份名单收敛成「只对标签分发这一条栈生效」。

## 4. 回归

- `python3 tests/native.test.py` → **1539 PASS / 0 FAIL**（基线未破）。
- 真包：`M2H_RESULT=OK`，`scnSegs=194`、`dialogLines=193`、`textFrames=195`。
- `tools/build_tjs2_test.sh` 的 REALTAP 一项仍是本沙箱既有失败（M129d 已用
  「未改动的 HEAD 同样失败」证过归属），本轮未再动它。

---

# M129g —— 图真的出来了：背景 + 立绘 + 对话框，致命错误弹窗消失

M129f 收尾时屏幕是「字有了、图和立绘全黑」。这一轮查明**主要不是解码器的问题，
是我们的测试样本本身是裁剪版**，并把真图接进来、把两个真 bug 修掉。

## 1. 先把「黑图」的归属查清楚

- 云主机上的样本 `senren_full` 只有 **42 MB / 42 张图**（`image/` 13 个、`bgimage/` 12 个、
  `fgimage/` 80 个、`evimage/` 4 个、`rule/` 4 个），而立绘控件目录里每个角色只有
  2 张 `.tlg`、没有 `<base>_<n>.txt` 图层表。
- 真包 `data.xp3`（2.31 GB，39045 条）里：`bgimage/` 97 个 67 MB、`fgimage/` 1793 个 82.6 MB、
  `image/` 137 个 23.3 MB，**`image/sys/title_bg_cn.png` 确实存在（647,684 字节）**，
  `bgimage/空_青空.png` 也在（293,108 字节）。
- 结论：`imageError=read::image/sys/title_bg_cn.png`、`ok=0/124` 是**样本缺文件**，
  不是 TLG/PNG/WEBP 解码链坏了。判据不能再用裁剪样本判「能不能看见图」。

## 2. 切一份「有图的最小可视包」接进真包

Windows 侧用 `_tmp/xp3_slice.py` 的解析器写了 `xp3_visual_slice.py`，从真包按需切：

| 内容 | 量 |
|---|---|
| `fgimage/１芳乃/` 全套（276 件） | 19.7 MB |
| `fgimage/３ムラサメ/` 全套（228 件） | 11.2 MB |
| `fgimage/芳乃.stand` `ムラサメ.stand` + 四个 `*_info.txt` | — |
| `bgimage/` 选 10 张（`空_青空`/`空_夕空`/`画面_黒`/`画面_白`/芳乃の部屋/リビング/通学路/教室/境内/廊下） | 6 MB |
| `image/sys/title_bg_cn.png` `extra_bg.png` `clickglyph.png` `autoskipmark.png` | 1.7 MB |
| `rule/` 全部（转场遮罩） | 3.6 MB |
| **合计** | **554 文件 / 41.68 MB** |

`xp3_visual_slice.py` 用 `ZIP_STORED` 落盘（PNG/TLG 本来已压缩），再 `FileBatchUpload`
拿 CDN URL、云主机 `curl` 下来用 Python `zipfile` 还原进 `/tmp/real_full` ——
两边文件系统不共享，这是跨机搬真实素材的实际通路。

## 3. 真包实测（`/tmp/full162`）

```
[fullplay] visual json=<{ … "picturedLayers":5,"picturedInWindow":5,"windowFills":1,
                            "imageDecoded":2,"imageFailures":1,
                            "imageError":"","imageFailReason":"read:cannot-open:sqscrmask" … }>
[host] scn sprites: img=124 stand=124 ok=75        ← 原来 0
M2H_RESULT=OK
```

- `imageDecoded=2`：`title_bg_cn.png`（标题底图）与 `bgimage/空_青空.png` 真的读出来解码了，
  最后一次成功后 `imageError` 被清成空串（原先是永远的 `read::image/sys/title_bg_cn.png`）。
- `stand ok=75`：芳乃 / ムラサメ 的 `.stand` + `<base>_0.txt` 图层表 + `*_info.txt` 索引
  + 逐件 `.tlg` 全部走通，75 次立绘基名解析成功（茉子/レナ不在这次切片里，所以还差 49）。
- `picturedLayers=5 / picturedInWindow=5`：窗口内实际有 5 个「有像素」的层
  （1 张背景 + 4 片立绘），坐标也落在窗口内（655/656 分别在 `811,372 337×617`、
  `766,308 276×698`）。
- 对白仍 193 句（宿主兜底渲染）、`textFrames=195`、`soundPlays=99`、`scnSegs=194`。

## 4. 两个真 bug（这轮代码改动）

1. **「文件不存在」被伪装成「空文件」** — `HostStreams.cpp` 的 `CreateBinaryRead` 对任何名字
   都 `new` 一个 `GBBinaryReadStream`，而 `ReadAll` 读不到时只是把 `data_` 留空。
   于是官方 `TJSCreateBinaryStreamForRead` 的 NULL 语义丢失：KAG 的 autoPath 永远轮不到，
   宿主也只能记一条「没有原因的 read 失败」。改成 `ReadAll` 的结果带出 `ok_`，
   读不到就 `delete` 并返回 `nullptr`。错误信息随之从 `read::x` 变成 `read:cannot-open:x`。
2. **`absoluteOrderMode` 缺成员** — `[backlay cond=Current.propget('fromTitle')]`
   → `MessageLayer.backupLayer` → `internalAssign` 读 `layer.absoluteOrderMode`；
   主体 `GalBoxLayer.tjs` 只有 `absolute`，没有这个成员 ⇒ 抛
   `Member "absoluteOrderMode" does not exist` ⇒ `sysscn/scenemode.ks` 第 23 行被判成
   **「致命的なエラー」**，整条 `syspage/uiload` UI 链断在那里。补 `var absoluteOrderMode = 0;`
   之后：`"fatal":""`、`lastDebug` 只剩 `*** Revision: 2122`，**那句红字弹窗不再出现**。

## 5. 边界

- `imageFailReason` 现在是 `read:cannot-open:sqscrmask` —— `sysscn/sqscr.tjs` 里
  `sqscrMaskFile = "sqscrmask"` 指向的文件本身不在包里（它在真包里叫别的名字/在别处），
  只是「屏幕遮罩」画不出来，不影响正文与立绘。
- 切片是有损的验证样本：`ok=75/124` 差的是没切进来的角色；不是引擎不认。
- 宿主对话框仍是兜底层（1280 宽的自动折行、30 号白字、178 透明底板），
  KAG 自己的 MessageLayer 排版还没接管。

## 6. 回归

- `python3 tests/native.test.py` → **1539 PASS / 0 FAIL**（流语义改成「读不到返回 NULL」
  没有打坏任何既有用例）。
- 真包：`M2H_RESULT=OK`，`fatal=""`，`imageDecoded=2`，`stand ok=75`，`picturedLayers=5`。

---

# M129h —— 图全绿（0 失败）+ pimg 解析器对上了真文件

## 1. 这一轮把「图像」这条线清零

| 判据 | M129g | 现在 |
|---|---|---|
| `imageFailures` | 1（`read:cannot-open:sqscrmask`） | **0** |
| `imageFailReason` | `read:cannot-open:sqscrmask` | **空** |
| `imageDecoded` | 2 | **3** |
| 立绘 `stand ok` | 75/124 | **116/124** |
| `picturedLayers / picturedInWindow` | 5 / 5 | 5 / 5 |
| 对白 / 剧本段 | 193 / 194 | 193 / 194 |

两件事：

1. **`image/sys/` 补进 autoPath**。`sysscn/sqscr.tjs` 的 `sqscrMaskFile = "sqscrmask"`
   是**裸名**，真文件叫 `image/sys/sqscrmask.png`（28,854 字节）。宿主 `decodeImage`
   的 autoPath 目录表里只有 `image/`，没有 `image/sys/`，所以「屏幕遮罩」一直报
   `read:cannot-open`。补一层目录后遮罩解析成功，`imageFailures` 归零。
2. **补切茉子 / レナ 两套立绘**（502 文件 / 25.01 MB，走同一条 CDN 通路），
   `stand ok` 从 75 涨到 **116/124**。剩下 8 次全是 `玄十郎.stand`：
   真包里**根本没有** `fgimage/玄十郎.stand`（只有 芳乃/茉子/レナ/小春/ムラサメ/芦花
   六份 `.stand`），所以这不是样本缺件，是这名配角走的是另一套立绘声明方式。

## 2. pimg（PSD UI）到底卡在哪：解析没问题，是没人请求

一直以为卡在「PSB 解不出来」。这轮把真 UI 文件切进来（`uipsd/cn/dialog_cn.pimg`
158,588 B + `window_cn` / `quickmenu` / `voicebar` / `chapter` / 等 9 张 + `uipsd/_func`，
共 46 文件 / 0.98 MB），真包跑完仍是 `pimgNames=0 / pimgBlocks=0 / bgPimgTries=2 / hits=0`
—— **没有一处代码去请求 pimg**。

于是加了一个自检口 `GALBOX_PIMG_TEST=<storage>`（启动阶段直接对真文件跑 `ParsePimg`）：

```
[pimgtest] uipsd/cn/dialog_cn.pimg bytes=158588 ok=1 names=33 blocks=30
           [#bg] [@confirm_off:defo] [@confirm_off:over] [@confirm_on:defo] [@confirm_on:over] [@cont_bg]
```

和 Python 独立解析的结果**逐项一致**：33 个控件名（`@<控件>:<状态>` + `_<组>`）、
30 个 RIFF/WEBP 像素块。结论：**pimg 容器解析是对的**，
缺的是 `[syspage uiload]` / `UILoader.tjs` 这条 UI 栈 —— 它现在是桩，
所以标题菜单、存读档界面、快捷菜单这些 `uipsd` 控件一个都不会被建出来。

## 3. 下一步（就剩两块，且已经定界）

- **UI 栈**：让 `[syspage uiload page=…]` 真的走 UILoader → 读 `uipsd/<page>_<lang>.pimg`
  → 按 `_func/*.func` 的控件顺序建层 → 每层取对应 `@控件:状态` 的 WEBP 块。
  这是「像不像原版」的唯一入口，也是存读档界面能不能显示的前提。
- **E-mote**：千恋的立绘动作（`Plugins.link("motionplayer.dll")`、`Motion.Player.useD3D`），
  属固有限制，不在「能玩」的必需路径上。

## 4. 回归

- `python3 tests/native.test.py` → **1539 PASS / 0 FAIL**。
- 真包：`M2H_RESULT=OK`、`fatal=""`、`imageFailures=0`、`stand ok=116/124`、`picturedLayers=5`。

## 5. 新增诊断开关

- `GALBOX_PIMG_TEST=<storage>`：启动时对指定 pimg 跑一遍 `ParsePimg`，
  打印 `bytes/ok/names/blocks` 和前 6 个控件名（判「解析器对不对」而不是「有没有人请求」）。

---

# M129i（2026-12-08）：把「ipa 出得来」这条闸门打开 —— 顺带修掉两个真 bug

这一轮不是加功能，是**攻 CI 的出包闸门**。结论先给：

| 项 | 修前 | 修后 |
| --- | --- | --- |
| macOS CI `TJS2 内核 + 宿主层编译与运行验证` | 红（`ar` 把静态库打成 96 字节空壳） | 绿 |
| `python3 tests/native.test.py` | 1539 PASS / 0 FAIL | **1546 PASS / 0 FAIL**（+7 条回归判据） |
| `bash tools/build_tjs2_test.sh`（CI 同一份脚本） | rc=1（REALTAP 场景红） | **rc=0，87 个 M2H_RESULT=OK** |
| xcodebuild → ipa | 因上一步红而整步 skip | 已放行（等 macOS runner 跑完） |

## 1. 死因一：22 MB 的 GNU 静态库把 macOS 的 `ar` 打挂

CI 日志原文：

```
ranlib: warning: archive member '/' not a mach-o file
[tjs2] libtjs2.a 构建成功 (96 bytes, 36 objs)
Undefined symbols for architecture arm64: "TJS::tTJS::tTJS()", ...
```

`native/TJS2/build/` **曾经整个入库**（3381 个文件 / 367 MB）。其中
`libtjs2.a` 是 Linux GNU ar 打的 —— GNU 归档里有一个名叫 `/` 的符号表成员。
macOS 的 cctools `ar/ranlib` 在这个档案上增量写入，直接退化成 96 字节空壳，
于是 M0 自测链接时所有 `TJS::` 符号全部未定义。

修法三层：

1. `tools/build_tjs2_test.sh`：打包前 `rm -f`，绝不在别人格式的档案上增量写；
   Darwin 走 `libtool -static`（macOS 生成 `.a` 的正路）。
2. 打完做**体积自检**（< 100 KB 当场炸，并 `ar -t` 列前 5 个成员），
   让失败点从「下游链接器吐 20 行 undefined symbols」前移到「打包这一步」。
3. `.gitignore` 忽略 `native/TJS2/build/`，把这 3381 个文件从索引里摘掉。

## 2. 死因二：GC 期析构抛出，把异常甩给了无关的脚本

REALTAP 夹具红了很久，报错长这样（而且被 harness 的 `%.140s` 切在多字节日文中间，
根本看不到内因）：

```
ファイル : first.ks   行 : 25   タグ : l
ファイル : system/LineBreak.asd   行 : 5   タグ : loop
Member "removeLayer" does not exist
```

顺藤摸到的真因，是**和 `l` 标签毫无关系**的一件事：

```
tTJSCustomObject::Finalize()
  → GalBoxLayer.finalize()
    → GalBoxVisual.removeLayer(_gid)   ← 此刻引擎正在拆，类对象已不可用
```

TJS2 的 GC 可以在任意一拍（包括别的标签执行到一半）回收没人引用的 Layer。
这时 `finalize()` 里抛出的异常不会有人接，会被**当前正在执行的脚本**捕获 ——
于是错误挂在完全无关的标签上。这类「随机 fatal」也是真机上偶发红字的同源隐患。

修法（`native/KAG/src/system/GalBoxLayer.tjs`）：

- `typeof GalBoxVisual === "undefined"` 软探测（直接读未定义的名字本身就会抛）；
- 整段 `try/catch` —— 析构失败最多是宿主侧少删一条画层记录，不该打断剧情链。

修后 REALTAP 真绿：

```
REALTAP after taps: tags=86 (start 14) title=1
                    st=sysscn/title.ks ... dt=...l:24,r:2
REALTAP verdict: clicks advanced the KAG scenario and sysjump carried it to title.ks
```

## 3. 顺带修掉的第三个 bug：十几个诊断字段从来没进过 payload

REALTAP 绿了之后脚本继续往前走，撞到 **REALSELECT**：

```
REALSELECT menu bits=2045 (want 2045)      ← 菜单建对了
FAIL: picking an option did not seek to its label — the choice does nothing
```

但同一条日志里明明有 `[host] scn seg 2: cursor=8` —— 选项**确实**跳到了 `*a` 并续播。
问题是判据要看的 `|sel=` 字段压根不在 JSON 里。回到 `HostBridge.cpp` 才看明白：
那段 payload 拼接的最后一条语句已经被 `;` 收尾（`catch(ech3)`），后面的
`+ "," + kag.mainConductor.__scnTimeCalls ...` 成了**孤儿表达式** —— 算完就丢。
被丢掉的字段有：`ex / seg / sel / menu / hist / imgs / slot / set / rs / hj / qs`。

修法：让这一段重新起一条 `global.__galbox_tap += ...` 语句并整体包 `try`（失败时打
`|diag:<msg>`）。修后字段回来了：

```
sel=1,2,1,*a,3,1,0,       ← 菜单 1 个 / 选项 2 个 / 已选 1 次 / 目标 *a / 跳转返回 3
seg=2/0:                  ← 续播了 2 段、未到底
ex=select,s,s,s
```

顺手把 `hc` 探针从 `kag.handlers` 改成 `kag.mainConductor.handlers`
（KAGEX 里没有 `kag.handlers`，那是 KAG3 的名字，探错对象只会恒打印 `hc=E`，
看起来像「ch handler 丢了」）。

## 4. 回归

- `tests/native.test.py` → **1546 PASS / 0 FAIL**（新增 7 条：析构不抛、payload
  不许再出现孤儿表达式、`sel` 字段在位、`hc` 探对对象、静态库先删再打 + 体积自检、
  构建产物不入库、REALTAP 报文放宽到 600 字节）。
- `tools/build_tjs2_test.sh` → **rc=0**，全场景 87 个 `M2H_RESULT=OK`。
- 真包判据不受影响（本轮改动只在析构与诊断两点上）。

## 5. 对「能不能玩」的意义

两条修的都是**产品级**问题，不是测试讨好：

- 析构抛出会把异常甩给无关标签 —— 真机上表现为「某个不相干的标签突然报错、
  剧情链断掉」，而且是**随机**的（取决于 GC 什么时候扫到旧层）。
- 诊断字段缺失会让「选项点了没反应」这类问题无法定位，判据也会误判。

下一轮继续沿「点得动 / 自己能玩」这条轴走（`_scnSegPlay` / 菜单 / 存读档已由宿主
自绘接管，uipsd PSD UI 属「像不像原版」而非「能不能玩」）。

## 6. 同轮补上的流通包兼容项：`patch.xp3` 覆盖层（M129j）

资源站流通的包里，`data.xp3` 之外常有 `patch.xp3` / `patch2.xp3` …：
**同名文件以后面的为准**。千恋自己的 `patch.xp3`（164 MB / 50 条）里全是
`ev*.pimg`（事件 CG）—— 不接这层，事件场景直接没图。

实现（`native/Engine/XP3Archive.hpp/.cpp`）：

- `open()` 成功装载后扫同目录（目录模式就扫该目录）里的 `patch*.xp3`，
  只认纯数字序号（`patch_bak.xp3` 这种不算），按序号从小到大挂载；
- `find` / `read` / `resolveResource` 三处**倒序**命中覆盖层；
- 命中补丁的条目必须交给**补丁自己**去读 —— 段偏移是相对它那个文件的，
  用主包的 `readAt` 会读到完全错的位置；
- 子档案 `isOverlay_ = true`，不再递归找 patch（防自引）。

判定方式（用两个内置夹具做区分性验证，不靠「看起来对」）：

| 文件 | 只在 data.xp3 | 只在 patch.xp3 | 两边都有（大小不同） |
| --- | --- | --- | --- |
| | `main.ks` 62 B ✅可读 | `fg/sakura.png` 4005 B ✅可读 | `startup.tjs` 52 B → **21 B**（补丁赢） |

```
entries=3 overlays=1
  overlay[0]=/tmp/real_patch/patch.xp3
  read(startup.tjs) ok=1 bytes=21        ← 主包里是 52，补丁覆盖生效
  read(fg/sakura.png) ok=1 bytes=4005    ← 只在补丁里
  read(main.ks) ok=1 bytes=62            ← 只在主包里，不受影响
```

回归：`tests/native.test.py` → **1550 PASS / 0 FAIL**；`tools/build_tjs2_test.sh` → rc=0 / 87 OK。

## 7. 出包结果

`M129i` 的侧载包已经真的产出来了（CI 两个 job 全绿，step 17「上传 iOS 27 侧载包」success）：

- `GalBoxNative-M129i-adhoc.ipa`（1,660,603 B）
- `GalBoxNative-M129i-unsigned.ipa`（1,641,120 B）

`tools/verify_ipa.py` → **15 PASS / 0 FAIL**（含 Mach-O arm64、可执行 2,011,888 B、
内置 XP3 演示包、零 WebView）。

## 8. 事件 CG：`evimage/` 目录 + pimg 容器解码（M129k）

两个缺口叠在一起，事件场景才会「黑屏」：

1. **图片解码的目录表里没有 `evimage/`**。事件 CG 就在这个目录（千恋
   410 件 / 166 MB），`patch.xp3` 补的也正是它。少了这层，剧情一到 CG 事件
   只会报 `read:cannot-open`。顺手把 `thum/`（章节缩略图）也认了。
2. **`.pimg`（PSB）不是能直接画的图**，而是几十个 RIFF/WEBP 块的容器
   （整图 + 按钮各状态）。宿主需要「挑出那一整块」：
   块数 == 名字数且有 `#` 开头的基名（`#bg` 这种没有 `:状态` 后缀）就取它，
   否则取**像素面积最大**的块（CG 主体最大，按钮/边框都是小件），
   面积拿不到再退回字节最大。

真容器实测（`uipsd/cn/dialog_cn.pimg`，33 个控件名 / 30 个块）：

```
[pimgtest] uipsd/cn/dialog_cn.pimg bytes=158588 ok=1 names=33 blocks=30
           [#bg] [@confirm_off:defo] ... pick=662x370 bytes=68872
```

`pick=` 这一步是和 `decodeImage` **同一个**取块函数，所以它证明的不是
「容器解得开」，而是「真的能拿出一张能画的 WEBP」。

真包回归不变：`dialogLines=193 / picturedLayers=5 / picturedInWindow=5 /
scnSegs=194 / soundPlays=99 / M2H_RESULT=OK`。

## 9. 第二个真样本：官方 KAG3 演示（M184）

广度一直只有「千恋」一个包。这次把官方演示包补齐跑起来了：

- 来源：`krkrsdl2/kag3` 的 `data/`（4.8 MB，KAG 3.32 stable rev.2）叠上
  `samples/pudemo/data-demo/`（覆盖层：bgimage / fgimage / image / rule /
  scenario），合成 59 个文件的最小流通包。以前跑不起来是因为少了
  `external/kag3` 那个空子模块。
- 首跑：`M2H_RESULT=OK`、`fatal=""`、`imageDecoded=7 / imageFailures=0`、
  `textVisiblePeak=495`、`taps=335 / lines=30`。**没有音频标签**，所以
  `soundPlays=0` 不是缺陷（这个包本身一首 bgm 都没有）。

但它只走了 30 句就停死（首本 `first.ks` 有 134 行正文），停点在
`*syokai_start` 的链接菜单：`[start_select] -> [link target=…] -> [end_select]`
-> `[s]`。335 次点击全烧在「回到菜单」这一个循环里。查出来两处：

1. **过渡调用形状 + 计数**（`GalBoxLayer.tjs`）。`GraphicLayer.tjs:120` 只传
   两个参数 `(elm, comp)`，于是 `method` 收到的是 elm 字典，原来直接
   `"" + method` 把字典 toString 成方法名、时长恒 0；更要紧的是
   `KAGLayer` 先 `window.transCount++` 再 super 下来，我们 `-1` 只抵得掉
   「成功走到那一行」的那次 —— 中途任一成员抛出（本包实测
   `Unknown failure : FFFFFFFF`），`++` 不还，`transCount` 卡 1，
   `[wt]` 的 `waitTransition` 就 `conductor.wait('trans')` 挂住，而单页模型
   永不发这个事件。现在：认两种调用形状，并在瞬时完成语义下把
   `transCount` 直接归 0。
2. **KAG3 的 `[link]` 可点区域**。官方 `MessageLayer.tjs:40` 走
   `parent.onButtonClick(linkNum)` → `processLink(num)`，而宿主这一拍只发
   无坐标的 `onPrimaryClick()`，永远选不中任何链接。现在点击驱动里补一条
   「有链接就点第一项」，闸门 `kag.mainConductor._selCount == 0`，
   KAGEX 的 `[sel]` 路径（千恋 193 句那条）一律不动。

后来的诊断（单拍诊断串补 `lt=` / `tc=` / `cs=`）给出确切断点：
`lt=wt / tc=0 / cs=0 / st8=Unknown failure : FFFFFFFF` —— `transCount` 是 0，
Conductor 也已停（status=0），所以**不是**在等过渡，是 `[wt]` 这一步直接抛了
一个 `TJS_E_FAIL`。`GALBOX_EXC_LOG` 里能看到的唯一相关异常是
`ctx=__installCompatTags msg=Member "handlers" does not exist`：这个包的
KAGWindow 上没有 `handlers`，兼容标签表整段早退。
试过把兼容表回退到 `kag.mainConductor.handlers` / `kag.getHandlers()`——
REALPLAY 立刻红（绑定靠 `incontextof this`，换字典不换上下文，`bg` 直接装丢），
已回退。结论：要修得连绑定上下文一起换，属下一轮的活。

继续往下挖，发现停死是**一串**「前后页 + 过渡」标签逐个卡住，收敛做法是
按单页模型把它们在解析层消费掉（`wt` / `trans` / `stoptrans` / `backlay` /
`layopt page=back`）：宿主没有动画时间轴，也没有背面页，等 'trans' 事件
永远等不到。`trans` 不能一丢了之 —— TRANS 用例要求过渡参数必须到宿主，
所以消费的同时仍调 `setLayerTransition(-1, ms, method)` 上报（宿主侧对
`id < 0` 只记账、不改层；真错层 id 仍报 `TJS_E_INVALIDPARAM`）。

修完后断点从 `wt` 一路前移到 **`[s]`**（等玩家在链接菜单里选一项），
而 `_selCount==0` 时的「点第一项」没有命中（`numLinks` 为 0）。
所以句数仍是 30 行（134 行正文）——**这一条仍未走完**，但每一个卡点
现在都能用一行状态复现（`lt=wt → trans → layopt → backlay → s`）。同时加了停点探针 `GALBOX_DBG_STALL=1`：跑包不推进
时直接读实时引擎的 `lastTagName / transCount / status`，不用再靠 `dt`
的累计次数猜。

千恋回归不变：`dialogLines=193 / picturedLayers=5 / picturedInWindow=5 /
scnSegs=194 / soundPlays=99 / M2H_RESULT=OK`。
**再往下一轮（M184g~j）**：把「链接菜单」真正接上。
官方 demo 的目录页是 `[start_select] -> [link target=*章节] -> [end_select]`，
而宿主此前把 `[link]` 当未知标签吞掉、`[s]` 也点不动，所以永远停在菜单上。

- `[link target=*label]` 在解析层收集（只收 `target=`，`exp=` 那种「点一下执行
  外部动作」不能自动选）；
- `[end_select]` / 有链接在手的 `[s]` 把收集到的目标按**轮换顺序**取一个，
  变成 `[jump]`。只取第一项会形成「目录→章节→目录」的同一屏死循环，轮换
  才是「玩家逐项点」的等价。
- `[history]` / `[current]` / `[record]` / `[nowait]` / `[endnowait]` 一并在
  解析层消费（宿主自己维护历史与层号，官方这几条要碰 MainWindow 层表）。
- 全部消费点收在一个按位开关 `__gbK3Mask` 后面，方便对照与回退。

**一个踩坑值得记**：`[s]` 不能无条件吞。吞掉之后标题页的「点一下继续」
也消失了，续游链断 —— REALSCNTAP 的判据从 137 位掉到 30 位（存档/读档/续播
三位全灭）。现在 `[s]` 的第 128 位默认**关掉**，只保留「这一屏收集过链接」
时才算菜单等待。

结果：官方 demo 从 30 句 → **80 句 / 134 行正文**（约 60%），仍然没有
fatal、`imageFailures=0`；千恋 193 句不变。

基线：`native.test.py` 1567 PASS / 0 FAIL；`build_tjs2_test.sh` 87 OK / 0 FAIL。

## 10. 出包这条线破了：macOS runner 池的真实可用标签（M184 首个包）

前面十几轮 ipa 出不来，长期被记成「GitHub 不给 mac 机器」，但真正的
原因是标签选错。2026-12-08 用一个只跑 `sw_vers` 的探测 workflflow
（`.github/workflows/probe-mac.yml`，矩阵 6 个标签）一次性问清楚：

| 标签 | 结果 | runner_name |
|---|---|---|
| `macos-15-intel` | **success**（秒派机器） | `GitHub Actions 1000000859` |
| `macos-14` | completed / cancelled | 空 |
| `macos-13` / `macos-15` / `macos-26` / `macos-latest` | 一直 queued，15 分钟被取消 | 空 |

结论：这个账号下免费池只有 **Intel 镜像**在正常派机器，`macos-latest`
（现在指向 arm64 的 macos-26）长期无容量。把 `build` job 的 `runs-on`
从 `macos-latest` 改成 `macos-15-intel` 后，同一份代码第一次真正跑完全流程：
18/18 步 success、13 分钟、`runner_name` 有值。

工具链（runner 上的实际版本）：Intel 主机 `/Applications/Xcode_16.4.app`，
`iPhoneOS18.5.sdk`，编译目标 `arm64-apple-ios15.0`。Intel 宿主交叉编 iOS arm64
不受影响，目标架构由 SDK 决定，与宿主 CPU 无关。

产物（M184，含前面整轮 KAG3 兼容改造）：
- `GalBoxNative-M184-adhoc.ipa` — 1,687,665 B
- `GalBoxNative-M184-unsigned.ipa` — 1,668,029 B
- `tools/verify_ipa.py`：**15 PASS / 0 FAIL**（Mach-O arm64、2,046,112 B
  非空壳、bundle id `com.galbox.native`、隐私清单与内置 XP3 演示包都在、
  零 WebView）
- 包内 `system/GalBoxKAGParser.tjs` 已含 `__gbK3Mask`，确认 M184 代码真的进了包，
  不是又打了旧源码。

**注意一个并发陷阱**：workflow 有 `concurrency: native-ipa-<ref>` 且
`cancel-in-progress: false`，旧 run 卡在队列里会一直占锁，新 push 的 run
只能干等（`jobs` 列表甚至是空数组）。换标签调试时先 `force-cancel` 掉旧 run。

## 11. 导入这条路：从「只转圈」到「不拷贝」和「能看见」

用户真机导入 2.31 GB 的 `data.xp3` 时，界面一直是转圈——查下来是
`LibraryViewController` 的旧实现只对 `.zip` 有逐条回调，文件夹 / `.xp3`
走的是单次 `copyItem`，系统不给任何进度。分两步改：

**M186（有进度）**
- `ImportHUD` 代替转圈 HUD：标题 / 进度条 / 百分比 / 明细（已拷字节 / 总量 /
  速度 / 剩余时间）/ 取消按钮。
- `FileImport.copyFile` 按 1 MB 分块读写信道（`read(upToCount:)`），块级回调
  换算成字节进度；`copyTree` 保留子目录结构逐文件走同一套。
- 整个文件夹都支持（内核 `XP3Archive::open` 对目录走 `openDir`，3 层内先找
  `data.xp3`、再找任意 `.xp3`、最后按散文件目录开）。

**M187（不拷贝 + 断点)**
- 选中后先 `PackageProbe.playableRoot` 探一次（直接读 11 字节比对内核的
  `kMark`：`58 50 33 0d 0a 20 0a 1a 8b 67 01`）。读得出来 → 存
  security-scoped bookmark（`linked-packages.json`），列表标「原地读取（未拷贝）」，
  玩的时候重新 `resolve` + `startAccessing`，内核直接 fopen，**不占第二份空间**。
- 读不出来（网盘/云端占位）才走拷贝兜底；拷贝加了
  `beginBackgroundTask`（切后台还能多跑一段，到期就停手）和**断点续拷**
  （目标同大小文件直接跳过，再导同一个接着拷）。
- 踩坑：`(try? url.resourceValues(...)?.isDirectory) == true` 编不过，`try?` 结果
  已经是 `URLResourceValues?`，再写 `?.` 会让 Swift 报
  「cannot use optional chaining on non-optional value」。正确写法是括号收在
  `try?` 外面。

产物：`GalBoxNative-M186-adhoc.ipa`（1,702,047 B）、`GalBoxNative-M187-adhoc.ipa`
（1,706,? 见 galbox_out），两份都 15 PASS / 0 FAIL。
