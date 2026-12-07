*start
@iscript
global.__chainOk = 0;
try { Scripts.execStorage("bytecode/bc_afterinit.tjs"); } catch(eC) { }
@endscript
[if exp="global.__chainOk == 42"]
链式OK。
[else]
链式NG。
[endif]
