*start
@iscript
global.__reg = 0;
kag.tagHandlers["mytag"] = function(elm) { global.__reg = 7; return 0; };
Scripts.execStorage("main/sys.tjs");
@endscript
[mytag]
[if exp="global.__reg == 7"]
登録OK。
[else]
登録NG。
[endif]
[mytag2]
[if exp="global.__reg2 == 9"]
外部OK。
[else]
外部NG。
[endif]
