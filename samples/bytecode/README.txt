真包（千恋＊万花 data.xp3）里最小三个 TJS2100 字节码样本
=========================================================

来源：2.2 GB 真实包 data.xp3 的 220 个 .tjs 中，193 个是 TJS2100 字节码。
这三个是从里挑的最小三份（解压后按文件头判定，不是按扩展名猜）。

  bc_min.tjs        352 B   最小的一个，夹具 BC 就用这份
  bc_afterinit.tjs  732 B   内含 Scripts.execStorage("sysscn/react.tjs")
  bc_boot.tjs      1300 B   调 System.getArgument

为什么留在这里：它们是「模拟器版」真包最普遍的一种脚本形态。用源码编译
必报 Syntax error，只有 LoadByteCode 能跑。样本进仓库，BC 判据才有真实
字节可用，不必依赖本地那份 2.2 GB 的包。

注意：这些是二进制，不是文本，编辑器里打开会是乱码，属正常。
