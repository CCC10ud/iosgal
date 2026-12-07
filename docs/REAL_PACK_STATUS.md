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
