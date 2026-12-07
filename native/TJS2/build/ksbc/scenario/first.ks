*start
@iscript
global.__bcOk = 0;
try { Scripts.execStorage("bytecode/bc_min.tjs"); global.__bcOk = 1; } catch(eB) { global.__bcOk = -1; }
@endscript
[if exp="global.__bcOk == 1"]
字节码OK。
[else]
字节码NG。
[endif]
