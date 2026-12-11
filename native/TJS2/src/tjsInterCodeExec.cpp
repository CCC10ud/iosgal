//---------------------------------------------------------------------------
/*
	TJS2 Script Engine
	Copyright (C) 2000 W.Dee <dee@kikyou.info> and contributors

	See details of license at "license.txt"
*/
//---------------------------------------------------------------------------
// Intermediate Code Execution
//---------------------------------------------------------------------------

#include <cstring>
#include <cstdio>
#include <execinfo.h>
#include <set>
#include <string>
#include <cstring>
#include "tjsCommHead.h"
#include <vector>

#include "tjsInterCodeExec.h"
#include <cstdio>
#include <cstdlib>
#include "tjsInterCodeGen.h"
#include "tjsScriptBlock.h"
#include "tjsError.h"
#include "tjs.h"
#include "tjsUtils.h"
#include "tjsNative.h"
#include "tjsArray.h"
#include "tjsDebug.h"

#ifdef ENABLE_DEBUGGER
#include "debugger.h"
#endif // ENABLE_DEBUGGER

namespace TJS
{
extern const tjs_char *GalBoxLastPropName;

// M97：兼容模式开关，见 tTJSInterCodeContext::PropGet 里的说明。
bool GalBoxLenientClassPropGet = false;
// M219：把 `AsObjectClosure*` 的严格转换也放开的开关（由宿主按 env 打开）。
// 真包里大量「拿一个整数/void 当对象用」的调用点分散在几十个 VM 操作里，
// 逐个 op 打补丁追不完；这里在唯一的收口处统一按「空闭包」处理。
bool GalBoxLenientObjClosure = false;
// 诊断：最近进入 ExecuteCode 的上下文名（不做栈式恢复，只需就近那个）。
const tjs_char *GalBoxCurCtx = NULL;
// 当前正在跑的 tTJS。tjsObject.cpp 里的 UI 兜底要从属性读点回调 TJS 函数，
// 而那里拿不到引擎指针（没有全局的 TJSGetEngine），所以在这里存一份。
tTJS *GalBoxEngine = NULL;
const tjs_char *GalBoxCurBlockName = NULL;

// M198：成员名监听。GALBOX_WATCH=成员1,成员2 —— 只要脚本侧调用/读取这些
// 成员就打印一行（带上下文名），用来定位「某个标签到底有没有走到某条链路」，
// 比反汇编字节码快得多。
static bool GalBoxWatchOn()
{
	static int on = -1;
	if(on < 0) on = std::getenv("GALBOX_WATCH") ? 1 : 0;
	return on == 1;
}
bool GalBoxWatchHit(const tjs_char *name)
{
	if(!name || !GalBoxWatchOn()) return false;
	const char *list = std::getenv("GALBOX_WATCH");
	if(!list) return false;
	// 成员名是宽字符，逐个把 needle 转成宽串再比
	std::string ls(list);
	size_t pos = 0;
	while(pos <= ls.size())
	{
		size_t comma = ls.find(',', pos);
		std::string one = ls.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
		if(!one.empty())
		{
			std::wstring w(one.begin(), one.end());
			if(std::wstring(name).find(w) != std::wstring::npos) return true;
		}
		if(comma == std::string::npos) break;
		pos = comma + 1;
	}
	return false;
}
static const tjs_int32 *GalBoxGetPCode = NULL;
static tTJSInterCodeContext *GalBoxGetPThis = NULL;
// M129：上下文栈（只给诊断用）。取成员失败时打一条 [stack]，能直接看出
// 「是谁在读这个成员」—— KAGEX 的 getEnvObject 读 `.class` 就靠它定位。
const tjs_char *GalBoxCtxRing[64] = {0};
const tjs_char **GalBoxCtxRingExtern() { return GalBoxCtxRing; }
// M129：当前是否在「解析/分发一个标签」的调用链里。KAGEX 在这里把标签属性
// 当**可选字段**读（`elm.class`、`elm.init` …），而 elm 在真引擎里是可缺键的
// 字典。只在这条链上把「普通对象缺成员」放宽成 void —— 全量放宽会让启动后
// 进入死循环（实测 900s 超时）。
bool GalBoxInTagExtract()
{
	static const wchar_t *names[] = {
		L"getCommandTarget", L"getEnvObject", L"checkTagExtract",
		L"onTagExtract", L"checkNextTag", L"getNextParseTag",
		L"checkExistentTag", L"execCommand", L"checkTag", NULL };
	for(int i = 0; i < 64 && GalBoxCtxRing[i]; ++i)
	{
		for(int j = 0; names[j]; ++j)
			if(!TJS_strcmp(GalBoxCtxRing[i], names[j])) return true;
	}
	return false;
}
// 给 tjsObject.cpp 用的取值入口（它在另一个编译单元里，直接 extern 变量
// 会撞命名空间，函数更省事）。
tTJS *GalBoxEngineExtern() { return GalBoxEngine; }
// 反汇编输出：宽字符 -> UTF-8 打到 stdout（TJS 自己的 console 输出被宿主吞了）
static void GalBoxDumpOut(const tjs_char *msg, void *data)
{
	if(!msg) return;
	char buf[2048]; int k = 0;
	for(const tjs_char *p = msg; *p && k < 2000; p++)
	{
		unsigned int c = (unsigned int)*p;
		if(c < 0x80) buf[k++] = (char)c;
		else if(c < 0x800) { buf[k++] = (char)(0xC0 | (c >> 6)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
		else { buf[k++] = (char)(0xE0 | (c >> 12)); buf[k++] = (char)(0x80 | ((c >> 6) & 0x3F)); buf[k++] = (char)(0x80 | (c & 0x3F)); }
	}
	buf[k] = 0;
	fputs(buf, stdout); fputc('\n', stdout);
}
// 诊断：记录最近一次「类上下文取成员失败」的名字，callvoid 时回打。
const tjs_char *GalBoxLastMissName = NULL;
const tjs_char *GalBoxLastMissCtx = NULL;
void GalBoxSetLenientClassPropGet(bool on) { GalBoxLenientClassPropGet = on; }
void GalBoxSetLenientObjClosure(bool on) { GalBoxLenientObjClosure = on; }

//---------------------------------------------------------------------------
// utility functions
//---------------------------------------------------------------------------
static void ThrowFrom_tjs_error_num(tjs_error hr, tjs_int num)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	TJSThrowFrom_tjs_error(hr, buf);
}
//---------------------------------------------------------------------------
static void ThrowInvalidVMCode()
{
	TJS_eTJSError(TJSInvalidOpecode);
}
//---------------------------------------------------------------------------
static void GetStringProperty(tTJSVariant *result, const tTJSVariant *str,
	const tTJSVariant &member)
{
	// processes properties toward strings.
	if(member.Type() != tvtInteger && member.Type() != tvtReal)
	{
		// M79 诊断：member 若是「类型看着像字符串、String 指针其实是野值」的
		// union 脏数据，下面 name[0] 会直接踩空（ASan: SEGV on 0x64）。
		const tjs_char *name = member.GetString();
		if (std::getenv("GALBOX_BC_DBG"))
			std::fprintf(stderr, "[vm] GSP type=%d str=%p strv=%p\n",
			             (int)member.Type(), (void*)name,
			             (void*)str->AsStringNoAddRef());
		if(!name) TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, TJS_W(""));

		if(!TJS_strcmp(name, TJS_W("length")))
		{
			// get string length
			const tTJSVariantString * s = str->AsStringNoAddRef();
			// M79：空串（""）在 TJS2 里 tTJSVariantString 是 NULL，
			// 空串取 .length 必须得到 0。原来这段只在 __CODEGUARD__ 打开时
			// 才判空，正常构建下就是 s->GetLength() 空指针调用 —— clang 把
			// 成员函数里的 if(!this) 当 UB 删掉，直接信号崩（ASan: SEGV
			// on 0x64，正是读 this 的成员偏移）。真包 system.tjs 里遍地
			// 空串求长度，这条不修就一步都走不过去。
			if(!s)
				*result = tTVInteger(0);
			else
				*result = tTVInteger(s->GetLength());
			return;
		}
		else if(name[0] >= TJS_W('0') && name[0] <= TJS_W('9'))
		{
			const tTJSVariantString * valstr = str->AsStringNoAddRef();
			const tjs_char *s = str->GetString();
			tjs_int n = TJS_atoi(name);
			tjs_int len = valstr->GetLength();
			if(n == len) { *result = tTJSVariant(TJS_W("")); return; }
			if(n<0 || n>len)
				TJS_eTJSError(TJSRangeError);
			tjs_char bf[2];
			bf[1] = 0;
			bf[0] = s[n];
			*result = tTJSVariant(bf);
			return;
		}

		// M215：字符串上读一个**不是字符串方法**的成员——TJS2 的脚本语义是
		// 「读不到就是 void」（KAGEX 到处写 `if (elm.storage === void)`，
		// 而 elm 常常就是一个字符串 storage 名）。原版这里抛 MEMBERNOTFOUND，
		// 真包 UILoader.uiloadParse 一进去就被打断。
		if(GalBoxLenientClassPropGet)
		{
			*result = tTJSVariant();
			return;
		}
		TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, name);
	}
	else // member.Type() == tvtInteger || member.Type() == tvtReal
	{
		const tTJSVariantString * valstr = str->AsStringNoAddRef();
		// M79：空串取数字下标（""[0]）在 TJS2 里应当得到空串。valstr 为空
		// 就是这种情况，先短路掉，别让后面那句 GetString() 落到空指针上。
		if(!valstr) { *result = tTJSVariant(TJS_W("")); return; }
		const tjs_char *s = str->GetString();
		if(!s) { *result = tTJSVariant(TJS_W("")); return; }
		tjs_int n = (tjs_int)member.AsInteger();
		tjs_int len = valstr->GetLength();
		if(n == len) { *result = tTJSVariant(TJS_W("")); return; }
		if(n<0 || n>len)
			TJS_eTJSError(TJSRangeError);
		tjs_char bf[2];
		bf[1] = 0;
		bf[0] = s[n];
		*result = tTJSVariant(bf);
		return;
	}
}
//---------------------------------------------------------------------------
static void SetStringProperty(tTJSVariant *param, const tTJSVariant *str,
	const tTJSVariant &member)
{
	// processes properties toward strings.
	if(member.Type() != tvtInteger && member.Type() != tvtReal)
	{
		const tjs_char *name = member.GetString();
		if(!name) TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, TJS_W(""));

		if(!TJS_strcmp(name, TJS_W("length")))
		{
			TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
		}
		else if(name[0] >= TJS_W('0') && name[0] <= TJS_W('9'))
		{
			TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
		}

		TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, name);
	}
	else // member.Type() == tvtInteger || member.Type() == tvtReal
	{
		TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
	}
}
//---------------------------------------------------------------------------
static void GetOctetProperty(tTJSVariant *result, const tTJSVariant *octet,
	const tTJSVariant &member)
{
	// processes properties toward octets.
	if(member.Type() != tvtInteger && member.Type() != tvtReal)
	{
		const tjs_char *name = member.GetString();
		if(!name) TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, TJS_W(""));

		if(!TJS_strcmp(name, TJS_W("length")))
		{
			// get string length
			tTJSVariantOctet *o = octet->AsOctetNoAddRef();
			if(o)
				*result = tTVInteger(o->GetLength());
			else
				*result = tTVInteger(0);
			return;
		}
		else if(name[0] >= TJS_W('0') && name[0] <= TJS_W('9'))
		{
			tTJSVariantOctet *o = octet->AsOctetNoAddRef();
			tjs_int n = TJS_atoi(name);
			tjs_int len = o?o->GetLength():0;
			if(n<0 || n>=len)
				TJS_eTJSError(TJSRangeError);
			*result = tTVInteger(o->GetData()[n]);
			return;
		}

		TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, name);
	}
	else // member.Type() == tvtInteger || member.Type() == tvtReal
	{
		tTJSVariantOctet *o = octet->AsOctetNoAddRef();
		tjs_int n = (tjs_int)member.AsInteger();
		tjs_int len = o?o->GetLength():0;
		if(n<0 || n>=len)
			TJS_eTJSError(TJSRangeError);
		*result = tTVInteger(o->GetData()[n]);
		return;
	}
}
//---------------------------------------------------------------------------
static void SetOctetProperty(tTJSVariant *param, const tTJSVariant *octet,
	const tTJSVariant &member)
{
	// processes properties toward octets.
	if(member.Type() != tvtInteger && member.Type() != tvtReal)
	{
		const tjs_char *name = member.GetString();
		if(!name) TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, TJS_W(""));

		if(!TJS_strcmp(name, TJS_W("length")))
		{
			TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
		}
		else if(name[0] >= TJS_W('0') && name[0] <= TJS_W('9'))
		{
			TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
		}

		TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, name);
	}
	else // member.Type() == tvtInteger || member.Type() == tvtReal
	{
		TJSThrowFrom_tjs_error(TJS_E_ACCESSDENYED, TJS_W(""));
	}
}

//---------------------------------------------------------------------------
// M79 诊断：最后 32 条被执行的 opcode（环型缓冲）。真包 system.tjs 里出现
// 「ra[1] 是整数却当成对象取属性」，说明前面的指令流已经错位；只打印失败
// 那条指令看不到上下文，这里留一圈轨迹。
static bool gOpRingOn = std::getenv("GALBOX_OP_RING") != nullptr;
static tjs_int32 gOpRing[32][5];
static int gOpRingPos = 0;
// M199：variant 转换失败时没有栈，只能靠操作环。这里记住当前在跑的上下文，
// 配合操作环把出错那条指令反汇编出来。
static tTJSInterCodeContext *GalBoxCurCtxObj = NULL;
static tTJSVariant *GalBoxCurDa = NULL;

// M206：TJS 侧调用栈（只留 ctx 名字），用于把异常现场打全。
static const tjs_char *GalBoxCtxStack[64];
static int GalBoxCtxDepth = 0;
const tjs_char *GalBoxCtxStackDump(int upto)
{
	std::fprintf(stderr, "[ctxstack]");
	for(int ci = GalBoxCtxDepth-1; ci >= 0 && ci >= GalBoxCtxDepth-upto; --ci)
		std::fprintf(stderr, " <- %ls", GalBoxCtxStack[ci] ? GalBoxCtxStack[ci] : TJS_W("?"));
	std::fprintf(stderr, "\n");
	// 顺带把最近几条 op 打出来（不需要 GALBOX_OP_RING 也记）：
	// 空对象访问的现场只有 ctx 名，没有 ip 就不知道是哪一句。
	{
		int n = gOpRingPos < 8 ? gOpRingPos : 8;
		for(int q = 0; q < n; ++q)
		{
			int k = (gOpRingPos - n + q) & 31;
			std::fprintf(stderr, "[nullaccess-op] ip=%-5d op=%-3d a=%d b=%d c=%d",
				(int)gOpRing[k][0], (int)gOpRing[k][1],
				(int)gOpRing[k][2], (int)gOpRing[k][3], (int)gOpRing[k][4]);
			std::fprintf(stderr, "\n");
		}
	}
	return GalBoxCtxStack[0];
}
struct GalBoxCtxGuard
{
	GalBoxCtxGuard(const tjs_char *n)
	{
		if(GalBoxCtxDepth < 64) GalBoxCtxStack[GalBoxCtxDepth] = n;
		GalBoxCtxDepth++;
	}
	~GalBoxCtxGuard() { GalBoxCtxDepth--; }
};
void GalBoxDumpRingAtCvt()
{
	static int left = 6;
	if(left <= 0) return;
	if(!GalBoxCurCtxObj) return;
	--left;
	std::fprintf(stderr, "[cvt-ring] ctx=%ls blk=%ls\n",
		GalBoxCurCtxObj->GetName() ? (const wchar_t*)GalBoxCurCtxObj->GetName() : L"-",
		GalBoxCurBlockName ? (const wchar_t*)GalBoxCurBlockName : L"-");
	for(int q = 0; q < 8; q++)
	{
		int k = (gOpRingPos - 8 + q) & 31;
		(void)k;
		tjs_int32 ip = gOpRing[k][0];
		if(ip < 0) continue;
		std::fprintf(stderr, "[cvt-ring] ip=%-6d op=%-3d a=%d b=%d c=%d d=%d\n",
			(int)ip, (int)gOpRing[k][1], (int)gOpRing[k][2], (int)gOpRing[k][3],
			(int)gOpRing[k][4]);
		if(q >= 5 && GalBoxCurDa)
		{
			for(int t = 0; t < 5; t++)
			{
				int idx = gOpRing[k][1 + t];
				if(idx < 0) continue;
				tTJSVariant *dv = TJS_GET_VM_REG_ADDR(GalBoxCurDa, idx);
				if(dv && dv->Type() == tvtString && dv->GetString())
					std::fprintf(stderr, "[cvt-ring]   da[%d]=\"%ls\"\n", idx, dv->GetString());
			}
		}
	}
}




// tTJSObjectProxy
//---------------------------------------------------------------------------
class tTJSObjectProxy : public iTJSDispatch2
{
/*
	a class that do:
	1. first access to the Dispatch1
	2. if failed, then access to the Dispatch2
*/
//	tjs_uint RefCount;

public:
	tTJSObjectProxy()
	{
//		RefCount = 1;
//		Dispatch1 = NULL;
//		Dispatch2 = NULL;
		// Dispatch1 and Dispatch2 are to be set by subsequent call of SetObjects
	};

	virtual ~tTJSObjectProxy()
	{
		if(Dispatch1) Dispatch1->Release();
		if(Dispatch2) Dispatch2->Release();
	};

	void SetObjects(iTJSDispatch2 *dsp1, iTJSDispatch2 *dsp2)
	{
		Dispatch1 = dsp1;
		Dispatch2 = dsp2;
		if(dsp1) dsp1->AddRef();
		if(dsp2) dsp2->AddRef();
	}

private:
	iTJSDispatch2 *Dispatch1;
	iTJSDispatch2 *Dispatch2;

public:
	// M79 诊断用：属性查找失败时要能看清 proxy 各自查了哪个对象。
	iTJSDispatch2 *DbgDispatch1() const { return Dispatch1; }
	iTJSDispatch2 *DbgDispatch2() const { return Dispatch2; }

	tjs_uint TJS_INTF_METHOD  AddRef(void)
	{
		return 1;
//		return ++RefCount;
	}

	tjs_uint TJS_INTF_METHOD  Release(void)
	{
		return 1;
/*
		if(RefCount == 1)
		{
			delete this;
			return 0;
		}
		else
		{
			RefCount--;
		}
		return RefCount;
*/
	}

//--
#define OBJ1 ((objthis)?(objthis):(Dispatch1))
#define OBJ2 ((objthis)?(objthis):(Dispatch2))

	tjs_error TJS_INTF_METHOD
	FuncCall(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	tTJSVariant *result,
		tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->FuncCall(flag, membername, hint, result, numparams, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->FuncCall(flag, membername, hint, result, numparams, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	FuncCallByNum(tjs_uint32 flag, tjs_int num, tTJSVariant *result,
		tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->FuncCallByNum(flag, num, result, numparams, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->FuncCallByNum(flag, num, result, numparams, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	PropGet(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	tTJSVariant *result,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->PropGet(flag, membername, hint, result, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->PropGet(flag, membername, hint, result, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	PropGetByNum(tjs_uint32 flag, tjs_int num, tTJSVariant *result,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->PropGetByNum(flag, num, result, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->PropGetByNum(flag, num, result, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	PropSet(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	const tTJSVariant *param,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->PropSet(flag, membername, hint, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->PropSet(flag, membername, hint, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	PropSetByNum(tjs_uint32 flag, tjs_int num, const tTJSVariant *param,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->PropSetByNum(flag, num, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->PropSetByNum(flag, num, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	GetCount(tjs_int *result, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->GetCount(result, membername, hint, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->GetCount(result, membername, hint, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	GetCountByNum(tjs_int *result, tjs_int num, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->GetCountByNum(result, num, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->GetCountByNum(result, num, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	PropSetByVS(tjs_uint32 flag, tTJSVariantString *membername,
		const tTJSVariant *param, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->PropSetByVS(flag, membername, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->PropSetByVS(flag, membername, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	EnumMembers(tjs_uint32 flag, tTJSVariantClosure *callback, iTJSDispatch2 *objthis)
	{
		return TJS_E_NOTIMPL;
	}

	tjs_error TJS_INTF_METHOD
	DeleteMember(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->DeleteMember(flag, membername, hint, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->DeleteMember(flag, membername, hint, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	DeleteMemberByNum(tjs_uint32 flag, tjs_int num, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->DeleteMemberByNum(flag, num, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->DeleteMemberByNum(flag, num, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	Invalidate(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->Invalidate(flag, membername, hint, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->Invalidate(flag, membername, hint, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	InvalidateByNum(tjs_uint32 flag, tjs_int num, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->InvalidateByNum(flag, num, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->InvalidateByNum(flag, num, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	IsValid(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->IsValid(flag, membername, hint, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->IsValid(flag, membername, hint, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	IsValidByNum(tjs_uint32 flag, tjs_int num, iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->IsValidByNum(flag, num, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->IsValidByNum(flag, num, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	CreateNew(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	iTJSDispatch2 **result,
		tjs_int numparams, tTJSVariant **param,	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->CreateNew(flag, membername, hint, result, numparams, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->CreateNew(flag, membername, hint, result, numparams, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	CreateNewByNum(tjs_uint32 flag, tjs_int num, iTJSDispatch2 **result,
		tjs_int numparams, tTJSVariant **param,	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->CreateNewByNum(flag, num, result, numparams, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->CreateNewByNum(flag, num, result, numparams, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	Reserved1()
	{
		return TJS_E_NOTIMPL;
	}

	tjs_error TJS_INTF_METHOD
	IsInstanceOf(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	const tjs_char *classname,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->IsInstanceOf(flag, membername, hint, classname, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->IsInstanceOf(flag, membername, hint, classname, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	IsInstanceOfByNum(tjs_uint32 flag, tjs_int num, const tjs_char *classname,
		iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->IsInstanceOfByNum(flag, num, classname, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->IsInstanceOfByNum(flag, num, classname, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	Operation(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	tTJSVariant *result,
		const tTJSVariant *param,	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->Operation(flag, membername, hint, result, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->Operation(flag, membername, hint, result, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	OperationByNum(tjs_uint32 flag, tjs_int num, tTJSVariant *result,
		const tTJSVariant *param,	iTJSDispatch2 *objthis)
	{
		tjs_error hr =
			Dispatch1->OperationByNum(flag, num, result, param, OBJ1);
		if(hr == TJS_E_MEMBERNOTFOUND && Dispatch1 != Dispatch2)
			return Dispatch2->OperationByNum(flag, num, result, param, OBJ2);
		return hr;
	}

	tjs_error TJS_INTF_METHOD
	NativeInstanceSupport(tjs_uint32 flag, tjs_int32 classid,
		iTJSNativeInstance **pointer)  { return TJS_E_NOTIMPL; }

	tjs_error TJS_INTF_METHOD
	ClassInstanceInfo(tjs_uint32 flag, tjs_uint num, tTJSVariant *value)
		{ return TJS_E_NOTIMPL;	}

	tjs_error TJS_INTF_METHOD
	Reserved2()
	{
		return TJS_E_NOTIMPL;
	}


	tjs_error TJS_INTF_METHOD
	Reserved3()
	{
		return TJS_E_NOTIMPL;
	}

};
#undef OBJ1
#undef OBJ2

//---------------------------------------------------------------------------
// tTJSVariantArrayStack
//---------------------------------------------------------------------------
// TODO: adjust TJS_VA_ONE_ALLOC_MIN
#define TJS_VA_ONE_ALLOC_MAX 1024
#define TJS_COMPACT_FREQ 10000
static tjs_int TJSCompactVariantArrayMagic = 0;

class tTJSVariantArrayStack
{
//	tTJSCriticalSection CS;

	struct tVariantArray
	{
		tTJSVariant *Array;
		tjs_int Using;
		tjs_int Allocated;
	};

	tVariantArray * Arrays; // array of array
	tjs_int NumArraysAllocated;
	tjs_int NumArraysUsing;
	tVariantArray * Current;
	tjs_int CompactVariantArrayMagic;
	tjs_int OperationDisabledCount;

	void IncreaseVariantArray(tjs_int num);

	void DecreaseVariantArray(void);

	void InternalCompact(void);


public:
	tTJSVariantArrayStack();
	~tTJSVariantArrayStack();

	tTJSVariant * Allocate(tjs_int num);

	void Deallocate(tjs_int num, tTJSVariant *ptr);

	void Compact() { InternalCompact(); }

} *TJSVariantArrayStack = NULL;
//---------------------------------------------------------------------------
tTJSVariantArrayStack::tTJSVariantArrayStack()
{
	NumArraysAllocated = NumArraysUsing = 0;
	Arrays = NULL;
	Current = NULL;
	OperationDisabledCount = 0;
	CompactVariantArrayMagic = TJSCompactVariantArrayMagic;
}
//---------------------------------------------------------------------------
tTJSVariantArrayStack::~tTJSVariantArrayStack()
{
	OperationDisabledCount++;
	tjs_int i;
	for(i = 0; i<NumArraysAllocated; i++)
	{
		delete [] Arrays[i].Array;
	}
	TJS_free(Arrays), Arrays = NULL;
}
//---------------------------------------------------------------------------
void tTJSVariantArrayStack::IncreaseVariantArray(tjs_int num)
{
	// increase array block
	NumArraysUsing++;
	if(NumArraysUsing > NumArraysAllocated)
	{
		Arrays = (tVariantArray*)
			TJS_realloc(Arrays, sizeof(tVariantArray)*(NumArraysUsing));
		NumArraysAllocated = NumArraysUsing;
		Current = Arrays + NumArraysUsing -1;
		Current->Array = new tTJSVariant[num];
	}
	else
	{
		Current = Arrays + NumArraysUsing -1;
	}

	Current->Allocated = num;
	Current->Using = 0;
}
//---------------------------------------------------------------------------
void tTJSVariantArrayStack::DecreaseVariantArray(void)
{
	// decrease array block
	NumArraysUsing--;
	if(NumArraysUsing == 0)
		Current = NULL;
	else
		Current = Arrays + NumArraysUsing-1;
}
//---------------------------------------------------------------------------
void tTJSVariantArrayStack::InternalCompact(void)
{
	// minimize variant array block
	OperationDisabledCount++;
	try
	{
		while(NumArraysAllocated > NumArraysUsing)
		{
			NumArraysAllocated --;
			delete [] Arrays[NumArraysAllocated].Array;
		}

		if(Current)
		{
			for(tjs_int i = Current->Using; i < Current->Allocated; i++)
				Current->Array[i].Clear();
		}

		if(NumArraysUsing == 0)
		{
			if(Arrays) TJS_free(Arrays), Arrays = NULL;
		}
		else
		{
			Arrays = (tVariantArray*)
				TJS_realloc(Arrays, sizeof(tVariantArray)*(NumArraysUsing));
		}
	}
	catch(...)
	{
		OperationDisabledCount--;
		throw;
	}
	OperationDisabledCount--;
}
//---------------------------------------------------------------------------
inline tTJSVariant * tTJSVariantArrayStack::Allocate(tjs_int num)
{
//		tTJSCSH csh(CS);

	if(!OperationDisabledCount && num < TJS_VA_ONE_ALLOC_MAX)
	{
		if(!Current || Current->Using + num > Current->Allocated)
		{
			IncreaseVariantArray( TJS_VA_ONE_ALLOC_MAX );
		}
		tTJSVariant *ret = Current->Array + Current->Using;
		Current->Using += num;
		return ret;
	}
	else
	{
		return new tTJSVariant[num];
	}
}
//---------------------------------------------------------------------------
inline void tTJSVariantArrayStack::Deallocate(tjs_int num, tTJSVariant *ptr)
{
//		tTJSCSH csh(CS);

	if(!OperationDisabledCount && num < TJS_VA_ONE_ALLOC_MAX)
	{
		Current->Using -= num;
		if(Current->Using == 0)
		{
			DecreaseVariantArray();
		}
	}
	else
	{
		delete [] ptr;
	}

	if(!OperationDisabledCount)
	{
		if(CompactVariantArrayMagic != TJSCompactVariantArrayMagic)
		{
			Compact();
			CompactVariantArrayMagic = TJSCompactVariantArrayMagic;
		}
	}
}
//---------------------------------------------------------------------------
static tjs_int TJSVariantArrayStackRefCount = 0;
//---------------------------------------------------------------------------
void TJSVariantArrayStackAddRef()
{
	if(TJSVariantArrayStackRefCount == 0)
	{
		TJSVariantArrayStack = new tTJSVariantArrayStack;
	}
	TJSVariantArrayStackRefCount++;
}
//---------------------------------------------------------------------------
void TJSVariantArrayStackRelease()
{
	if(TJSVariantArrayStackRefCount == 1)
	{
		delete TJSVariantArrayStack;
		TJSVariantArrayStack = NULL;
		TJSVariantArrayStackRefCount = 0;
	}
	else
	{
		TJSVariantArrayStackRefCount--;
	}
}
//---------------------------------------------------------------------------
void TJSVariantArrayStackCompact()
{
	TJSCompactVariantArrayMagic++;
}
//---------------------------------------------------------------------------
void TJSVariantArrayStackCompactNow()
{
	if(TJSVariantArrayStack) TJSVariantArrayStack->Compact();
}
//---------------------------------------------------------------------------
//---------------------------------------------------------------------------



//---------------------------------------------------------------------------
// tTJSInterCodeContext ( class definitions are in tjsInterCodeGen.h )
//---------------------------------------------------------------------------
void tTJSInterCodeContext::ExecuteAsFunction(iTJSDispatch2 *objthis,
	tTJSVariant **args, tjs_int numargs, tTJSVariant *result, tjs_int start_ip)
{
	// M80：参数区是 ra-3, ra-4, ... ra-(FuncDeclArgCount+2)，寄存器区必须
	// 在左侧为形参预留 FuncDeclArgCount 个位置。原实现只留了 reserve(2)，
	// 形参多于 0 个时就会写穿到栈上别的帧，把上层帧的 ra[-2]（this）冲掉，
	// 表现为 this 变成整数 1、随后所有属性访问都 member-not-found。
	tjs_int num_alloc = MaxVariableCount + VariableReserveCount +
		FuncDeclArgCount + 1 + MaxFrameCount;
	TJSVariantArrayStackAddRef();
//	AddRef();
//	if(objthis) objthis->AddRef();
	GalBoxCtxGuard __gbCtxGuard(Name);
	// M240：调用深度上限。真实 KAGEX 的某条 UI 链（syspage uiload）在没有
	// 某成员时是**无限递归**，PC 上靠真正的栈把它撑到崩溃（我们实测
	// SIGSEGV，无 null access、无异常）。给 VM 一个上限，超了抛可捕获的
	// TJS 异常，让游戏自己的 try/catch 接住、链路继续往下走。
	static thread_local int __gbDepth = 0;
	struct __GbDepthGuard {
		bool over;
		__GbDepthGuard() : over(false) { if(++__gbDepth > 600) over = true; }
		~__GbDepthGuard() { --__gbDepth; }
	} __gbDg;
	try
	{
		if(__gbDg.over)
		{
			if(result) result->Clear();
			TJS_eTJSError(TJS_W("Too deep recursion"));
		}
		tTJSVariant *regs =
			TJSVariantArrayStack->Allocate(num_alloc);
		// M230：寄存器区**必须整体清零**。TJS2 的字节码会访问
		// ra[-3-k]（形参）与 VariableReserveCount 预留下的负方向槽，
		// 这些槽如果留着上一次帧的残留，脚本会读到「随机值」，
		// 表现为 uipsdinfo.normalize 里 `_thisClass.length == 95`
		// 这种莫名成立的比较，然后 throw Exception 把整条 UI 链打断。
		// 原版靠 Allocate 返回新数组（默认构造清空）保证干净，我们的
		// 栈式复用会残留，这里显式清一遍。
		for(tjs_int z = 0; z < num_alloc; z++) regs[z].Clear();

		tTJSVariant *ra = regs + MaxVariableCount + VariableReserveCount +
			FuncDeclArgCount; // register area

		// objthis-proxy

		tTJSObjectProxy proxy;
		if(objthis)
		{
			proxy.SetObjects(objthis, Block->GetTJS()->GetGlobalNoAddRef());
			// TODO: caching of objthis-proxy

			ra[-2] = &proxy;
		}
		else
		{
			proxy.SetObjects(NULL, NULL);

			iTJSDispatch2 *global = Block->GetTJS()->GetGlobalNoAddRef();

			ra[-2].SetObject(global, global);
		}

/*
		if(objthis)
		{
			// TODO: caching of objthis-proxy
			tTJSObjectProxy *proxy = new tTJSObjectProxy();
			proxy->SetObjects(objthis, Block->GetTJS()->GetGlobalNoAddRef());

			ra[-2] = proxy;

			proxy->Release();
		}
		else
		{
			iTJSDispatch2 *global = Block->GetTJS()->GetGlobalNoAddRef();

			ra[-2].SetObject(global, global);
		}
*/
		if(TJSStackTracerEnabled()) TJSStackTracerPush(this, false);

		// check whether the objthis is deleting
		if(TJSWarnOnExecutionOnDeletingObject && TJSObjectFlagEnabled() &&
			Block->GetTJS()->GetConsoleOutput())
			TJSWarnIfObjectIsDeleting(Block->GetTJS()->GetConsoleOutput(), objthis);

#ifdef ENABLE_DEBUGGER
		ScopeKey oldkey;
		tTJSVariant* oldra = NULL;
#endif	// ENABLE_DEBUGGER
		try
		{
			ra[-1].SetObject(objthis, objthis);
			ra[0].Clear();
			{
				static int dbgEnter = 0;
				bool force = Name && TJS_strstr(Name, TJS_W("normalize")) != NULL;
				static int normEnter = 0;
				if (force && normEnter > 6) force = false;
				if (force) normEnter++;
				if (gOpRingOn && (dbgEnter < 400 || force)) {
					dbgEnter++;
					std::fprintf(stderr,
					             "[vm] enter name=%ls argc=%d numargs=%d maxvar=%d n=%d this_t=%d\n",
					             Name ? (const wchar_t*)Name : L"(null)",
					             (int)FuncDeclArgCount, (int)numargs,
					             (int)MaxVariableCount, (int)num_alloc,
					             (int)ra[-2].Type());
				}
			}

			// transfer arguments
			if(numargs >= FuncDeclArgCount)
			{
				// given arguments are greater than or equal to desired arguments
				if(FuncDeclArgCount)
				{
					tTJSVariant *r = ra - 3;
					tTJSVariant **a = args;
					tjs_int n = FuncDeclArgCount;
					while(true)
					{
						*r = **(a++);
						n--;
						if(!n) break;
						r--;
					}
				}
			}
			else
			{
				// given arguments are less than desired arguments
				tTJSVariant *r = ra - 3;
				tTJSVariant **a = args;
				tjs_int i;
				for(i = 0; i<numargs; i++) *(r--) = **(a++);
				for(; i<FuncDeclArgCount; i++) (r--)->Clear();
			}

			// collapse into array when FuncDeclCollapseBase >= 0
			if(FuncDeclCollapseBase >= 0)
			{
				tTJSVariant *r = ra - 3 - FuncDeclCollapseBase; // target variant
				iTJSDispatch2 * dsp = TJSCreateArrayObject();
				*r = tTJSVariant(dsp, dsp);
				dsp->Release();

				if(numargs > FuncDeclCollapseBase)
				{
					// there are arguments to store
					for(tjs_int c = 0, i = FuncDeclCollapseBase; i < numargs; i++, c++)
						dsp->PropSetByNum(0, c, args[i], dsp);
				}
			}

#ifdef ENABLE_DEBUGGER
			if( TJSEnableDebugMode && ::IsDebuggerPresent() ) {
				tjs_int ine_no = Block->SrcPosToLine( CodePosToSrcPos(start_ip) );
				TJSDebuggerHook( DBGHOOK_PREV_CALL, Block->GetName(), ine_no );
			}
			oldkey = DebuggerScopeKey;
			oldra = DebuggerRegisterArea;
			TJSDebuggerGetScopeKey( DebuggerScopeKey, GetClassName().c_str(), GetName(), Block->GetName(), start_ip );
			DebuggerRegisterArea = ra;
#endif	// ENABLE_DEBUGGER
			// execute
			ExecuteCode(ra, start_ip, args, numargs, result);
		}
		catch(...)
		{
#ifdef ENABLE_DEBUGGER
			// ���ɖ߂�
			DebuggerScopeKey = oldkey;
			DebuggerRegisterArea = oldra;
#endif	// ENABLE_DEBUGGER
#if 0
			for(tjs_int i=0; i<num_alloc; i++) regs[i].Clear();
#endif
			ra[-2].Clear(); // at least we must clear the object placed at local stack
			TJSVariantArrayStack->Deallocate(num_alloc, regs);
			if(TJSStackTracerEnabled()) TJSStackTracerPop();
			throw;
		}

#ifdef ENABLE_DEBUGGER
		// ���ɖ߂�
		DebuggerScopeKey = oldkey;
		DebuggerRegisterArea = oldra;
#endif	// ENABLE_DEBUGGER
#if 0
		for(tjs_int i=0; i<MaxVariableCount + VariableReserveCount; i++)
			regs[i].Clear();
#endif
		ra[-2].Clear(); // at least we must clear the object placed at local stack

		TJSVariantArrayStack->Deallocate(num_alloc, regs);

		if(TJSStackTracerEnabled()) TJSStackTracerPop();
	}
	catch(...)
	{
//		if(objthis) objthis->Release();
//		Release();
		TJSVariantArrayStackRelease();
		throw;
	}
//	if(objthis) objthis->Release();
//	Release();
	TJSVariantArrayStackRelease();
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::DisplayExceptionGeneratedCode(tjs_int codepos,
	const tTJSVariant *ra)
{
	// P9 (GalBox, run #51): 官方这个「异常时打印 VM 反汇编 + 全寄存器 dump」
	// 是**纯调试诊断**, 对异常语义无任何作用 —— 真正抛错的是紧随其后的
	// TJS_eTJSScriptError, 宿主也通过 CaptureCurrentException 独立拿到了
	// fatal/fatalBlock/fatalLine。但它遍历**全部**寄存器槽位(含未初始化的
	// 垃圾 object 槽), TJSVariantToReadableString 处理坏闭包时是 UB:
	// macOS clang 侥幸不 fault, Linux/glibc 下 gdb 栈稳定崩在
	// DisplayExceptionGeneratedCode -> TJSVariantToReadableString。
	// 商业游戏一旦 throw 就会命中, 等于「报个错就把进程带崩」。短路掉它,
	// 异常照常抛出、诊断由宿主负责, 与官方行为等价且跨平台安全。
	(void)codepos;
	(void)ra;
	return;
	tTJS *tjs = Block->GetTJS();
	ttstr info(
		TJS_W("==== An exception occured at ") +
		GetPositionDescriptionString(codepos) +
		TJS_W(", VM ip = ") + ttstr(codepos) + TJS_W(" ===="));
	tjs_int info_len = info.GetLen();

	tjs->OutputToConsole(info.c_str());
	tjs->OutputToConsole(TJS_W("-- Disassembled VM code --"));
	DisassenbleSrcLine(codepos);

	tjs->OutputToConsole(TJS_W("-- Register dump --"));

	const tTJSVariant *ra_start = ra - (MaxVariableCount + VariableReserveCount);
	tjs_int ra_count = MaxVariableCount + VariableReserveCount + 1 + MaxFrameCount;
	ttstr line;
	for(tjs_int i = 0; i < ra_count; i ++)
	{
		ttstr reg_info = TJS_W("%") + ttstr(i - (MaxVariableCount + VariableReserveCount))
			+ TJS_W("=") + TJSVariantToReadableString(ra_start[i]);
		if(line.GetLen() + reg_info.GetLen() + 2 > info_len)
		{
			tjs->OutputToConsole(line.c_str());
			line = reg_info;
		}
		else
		{
			if(!line.IsEmpty()) line += TJS_W("  ");
			line += reg_info;
		}
	}

	if(!line.IsEmpty())
	{
		tjs->OutputToConsole(line.c_str());
	}

	tjs->OutputToConsoleSeparator(TJS_W("-"), info_len);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::ThrowScriptException(tTJSVariant &val,
	tTJSScriptBlock *block, tjs_int srcpos)
{
	tTJSString msg;
	if(val.Type() == tvtObject)
	{
		try
		{
			tTJSVariantClosure clo = val.AsObjectClosureNoAddRef();
			if(clo.Object != NULL)
			{
				tTJSVariant v2;
				static tTJSString message_name(TJS_W("message"));
				tjs_error hr = clo.PropGet(0, message_name.c_str(),
					message_name.GetHint(), &v2, NULL);
				if(TJS_SUCCEEDED(hr))
				{
					msg = ttstr(TJS_W("script exception : ")) + ttstr(v2);
				}
			}
		}
		catch(...)
		{
		}
	}

	if(msg.IsEmpty())
	{
		msg = TJS_W("script exception");
	}

	TJS_eTJSScriptException(msg, this, srcpos, val);
}
//---------------------------------------------------------------------------
// M127e：TJS 执行上下文深度（供 Debug.callStackDepth 读）。
// KAG 的致命错误报告要读 Debug.callStackDepth 才能把调用栈打出来；以前这里
// 是一个恒返回 0 的占位，KAG 自己一读就报 "Member callStackDepth does not
// exist"（KAG 错误报告自身失败，行号与调用栈全丢）。
int &GalBoxExecDepthRef()
{
	static int d = 0;
	return d;
}
//---------------------------------------------------------------------------
tjs_int tTJSInterCodeContext::ExecuteCode(tTJSVariant *ra_org, tjs_int startip,
	tTJSVariant **args, tjs_int numargs, tTJSVariant *result)
{
	// execute VM codes
	//
	// M127e：**深递归保护**。真包（千恋＊万花 全脚本切片）会撞上一个属性
	// setter 自我递归（`SystemConfig.quickMenuPrevScn`，由 Utils.tjs 里的
	// createPropertyProxy 造出来的代理属性），以前直接把宿主栈打穿 →
	// SIGSEGV → iOS 上就是闪退。这里在进入每个 TJS 执行上下文时计数，
	// 超过上限就抛 TJS 异常，让脚本层的 try/catch 和我们的 execStorage
	// 错误链接管：报错可以，闪退不行。
	// 512 层：真包里正常嵌套（场景递归、事件回调）远到不了这个量级。
	// 注意：g++ 不允许局部结构体里有 static 数据成员（CI 上就是这么红的：
	//   error: static data member 'kLimit' not allowed in local struct），
	// 所以上限做成函数内的 const，而不是结构体里的静态常量。
	const int galboxDepthLimit = 512;
	struct GalBoxDepthGuard {
		static int &Depth() { return GalBoxExecDepthRef(); }
		GalBoxDepthGuard() { ++Depth(); }
		~GalBoxDepthGuard() {
			const int d = Depth() - 1;
			if(d >= 0 && d < 64) GalBoxCtxRing[d] = NULL;
			--Depth();
		}
	};
	if(GalBoxDepthGuard::Depth() >= galboxDepthLimit)
	{
		TJS_eTJSError(TJS_W("stack overflow (TJS call depth exceeded 512)"));
	}
	GalBoxDepthGuard __galbox_depth_guard;

	tjs_int32 *codesave;
	GalBoxCurCtx = Name;
	GalBoxCurBlockName = Block ? Block->GetName() : NULL;
	{
		// GALBOX_DISASM=<函数名子串>：第一次进入该函数上下文时把它的字节码
		// 反汇编到 stderr。真包大量 .tjs 是 TJS2100 字节码，没有源码时这是
		// 唯一能看清游戏自己在做什么的通道。
		static const char *disWant = std::getenv("GALBOX_DISASM");
		static const char *disBlock = std::getenv("GALBOX_DISASM_BLOCK");
		static std::set<std::string> disDone;
		if(disBlock && GalBoxCurBlockName) {
			char bb[256]; int k2 = 0;
			for(const tjs_char *q = GalBoxCurBlockName; *q && k2 < 250; ++q)
				bb[k2++] = (*q < 128) ? (char)*q : '?';
			bb[k2] = 0;
			char nb2[256]; int k3 = 0;
			if(Name) for(const tjs_char *q = Name; *q && k3 < 250; ++q)
				nb2[k3++] = (*q < 128) ? (char)*q : '?';
			nb2[k3] = 0;
			std::string key = std::string(bb) + "|" + nb2;
			if(std::strstr(bb, disBlock) && disDone.insert(key).second) {
				std::fprintf(stderr, "[disasm] === %s @ %s ===\n", nb2, bb);
				try {
					Disassemble([](const tjs_char *m, void *){
						std::fprintf(stderr, "[dis] %ls\n", (const wchar_t*)m);
					}, NULL, 0, 0x7fffffff);
				} catch(...) {}
			}
		}
		if(disWant && Name) {
			char nb[256]; int k = 0;
			for(const tjs_char *q = Name; *q && k < 250; ++q) nb[k++] = (*q < 128) ? (char)*q : '?';
			nb[k] = 0;
			if(std::strstr(nb, disWant) && disDone.insert(nb).second) {
				std::fprintf(stderr, "[disasm] === %s @ %ls ===\n", nb,
					GalBoxCurBlockName ? (const wchar_t*)GalBoxCurBlockName : L"-");
				for(int d = 0; d < GalBoxDepthGuard::Depth() && d < 24; ++d)
					if(GalBoxCtxRing[d])
						std::fprintf(stderr, "[disasm-stack] %d %ls\n", d,
							(const wchar_t*)GalBoxCtxRing[d]);
				try {
					Disassemble([](const tjs_char *m, void *){
						std::fprintf(stderr, "[dis] %ls\n", (const wchar_t*)m);
					}, NULL, 0, 0x7fffffff);
				} catch(...) {}
			}
		}
	}
	GalBoxEngine = Block->GetTJS();
	GalBoxCurCtxObj = this;
	GalBoxCurDa = DataArea;
	{
		const int d = GalBoxDepthGuard::Depth() - 1;
		if(d >= 0 && d < 64) GalBoxCtxRing[d] = Name;
	}
	// GALBOX_DUMP_CTX=<子串>：反汇编名字含该子串的上下文，用来读真包字节码。
	{
		static const char *dumpctx = getenv("GALBOX_DUMP_CTX");
		if(dumpctx && Name)
		{
			char nb[512]; int k=0;
			for(const tjs_char *p = Name; *p && k < 500; p++) nb[k++] = (*p < 128) ? (char)*p : '?';
			nb[k] = 0;
			if(strstr(nb, dumpctx))
			{
				static int dumped = 0;
				if(dumped < 40)
				{
					dumped++;
					printf("[dump] ctx=%s ip=%d size=%d\n", nb, (int)startip, (int)GetCodeSize());
					fflush(stdout);
					Disassemble(GalBoxDumpOut, NULL, 0, GetCodeSize() - 1);
					fflush(stdout);
				}
			}
		}
	}
	try
	{
		tjs_int32 *code = codesave = CodeArea + startip;

		if(TJSStackTracerEnabled()) TJSStackTracerSetCodePointer(CodeArea, &codesave);
#ifdef ENABLE_DEBUGGER
		bool is_enable_debugger = false;
		if( TJSEnableDebugMode && ::IsDebuggerPresent() ) {
			is_enable_debugger = true;
		}
#endif	// ENABLE_DEBUGGER

		tTJSVariant *ra = ra_org;
		tTJSVariant *da = DataArea;

		bool flag = false;

#ifdef ENABLE_DEBUGGER
		tjs_int cur_line_no = -1;
#endif	// ENABLE_DEBUGGER
		while(true)
		{
#ifdef ENABLE_DEBUGGER
			if( is_enable_debugger ) {
				tjs_int next_line_no = Block->SrcPosToLine( CodePosToSrcPos(code-CodeArea) );
				if( cur_line_no != next_line_no ) {
					cur_line_no = next_line_no;
					TJSDebuggerHook( DBGHOOK_PREV_EXE_LINE, Block->GetName(), cur_line_no, this );
				}
			}
#endif	// ENABLE_DEBUGGER
			codesave = code;
			if (gOpRingOn) {
				int k = gOpRingPos++ & 31;
				gOpRing[k][0] = (tjs_int32)(code - CodeArea);
				gOpRing[k][1] = code[0];
				gOpRing[k][2] = code[1];
				gOpRing[k][3] = code[2];
				gOpRing[k][4] = code[3];
			}
			switch(*code)
			{
			case VM_NOP:
				code ++;
				break;

			case VM_CONST:
				TJS_GET_VM_REG(ra, code[1]).CopyRef(TJS_GET_VM_REG(da, code[2]));
				code += 3;
				break;

			case VM_CP:
				TJS_GET_VM_REG(ra, code[1]).CopyRef(TJS_GET_VM_REG(ra, code[2]));
				code += 3;
				break;

			case VM_CL:
				TJS_GET_VM_REG(ra, code[1]).Clear();
				code += 2;
				break;

			case VM_CCL:
				ContinuousClear(ra, code);
				code += 3;
				break;

			case VM_TT:
				flag = TJS_GET_VM_REG(ra, code[1]).operator bool();
				code += 2;
				break;

			case VM_TF:
				flag = !(TJS_GET_VM_REG(ra, code[1]).operator bool());
				code += 2;
				break;

			case VM_CEQ:
				flag = TJS_GET_VM_REG(ra, code[1]).NormalCompare(
					TJS_GET_VM_REG(ra, code[2]));
				code += 3;
				break;

			case VM_CDEQ:
				flag = TJS_GET_VM_REG(ra, code[1]).DiscernCompare(
					TJS_GET_VM_REG(ra, code[2]));
				if(std::getenv("GALBOX_CDEQ_DBG") && Name &&
				   TJS_strstr(Name, TJS_W("normalize")))
				{
					const tTJSVariant &va = TJS_GET_VM_REG(ra, code[1]);
					const tTJSVariant &vb = TJS_GET_VM_REG(ra, code[2]);
					std::fprintf(stderr, "[cdeq] a(t%d)=", (int)va.Type());
					if(va.Type()==tvtString&&va.GetString()) std::fprintf(stderr, "\"%ls\"", (const wchar_t*)va.GetString());
					else if(va.Type()==tvtInteger) std::fprintf(stderr, "%lld", (long long)va.AsInteger());
					std::fprintf(stderr, " b(t%d)=", (int)vb.Type());
					if(vb.Type()==tvtString&&vb.GetString()) std::fprintf(stderr, "\"%ls\"", (const wchar_t*)vb.GetString());
					else if(vb.Type()==tvtInteger) std::fprintf(stderr, "%lld", (long long)vb.AsInteger());
					std::fprintf(stderr, " -> %d\n", (int)flag);
				}
				code += 3;
				break;

			case VM_CLT:
				flag = TJS_GET_VM_REG(ra, code[1]).GreaterThan(
					TJS_GET_VM_REG(ra, code[2]));
				code += 3;
				break;

			case VM_CGT:
				flag = TJS_GET_VM_REG(ra, code[1]).LittlerThan(
					TJS_GET_VM_REG(ra, code[2]));
				code += 3;
				break;

			case VM_SETF:
				TJS_GET_VM_REG(ra, code[1]) = flag;
				code += 2;
				break;

			case VM_SETNF:
				TJS_GET_VM_REG(ra, code[1]) = !flag;
				code += 2;
				break;

			case VM_LNOT:
				TJS_GET_VM_REG(ra, code[1]).logicalnot();
				code += 2;
				break;

			case VM_NF:
				flag = !flag;
				code ++;
				break;

			case VM_JF:
				if(flag)
					TJS_ADD_VM_CODE_ADDR(code, code[1]);
				else
					code += 2;
				break;

			case VM_JNF:
				if(!flag)
					TJS_ADD_VM_CODE_ADDR(code, code[1]);
				else
					code += 2;
				break;

			case VM_JMP:
				TJS_ADD_VM_CODE_ADDR(code, code[1]);
				break;

			case VM_INC:
				TJS_GET_VM_REG(ra, code[1]).increment();
				code += 2;
				break;

			case VM_INCPD:
				OperatePropertyDirect0(ra, code, TJS_OP_INC);
				code += 4;
				break;

			case VM_INCPI:
				OperatePropertyIndirect0(ra, code, TJS_OP_INC);
				code += 4;
				break;

			case VM_INCP:
				OperateProperty0(ra, code, TJS_OP_INC);
				code += 3;
				break;

			case VM_DEC:
				TJS_GET_VM_REG(ra, code[1]).decrement();
				code += 2;
				break;

			case VM_DECPD:
				OperatePropertyDirect0(ra, code, TJS_OP_DEC);
				code += 4;
				break;

			case VM_DECPI:
				OperatePropertyIndirect0(ra, code, TJS_OP_DEC);
				code += 4;
				break;

			case VM_DECP:
				OperateProperty0(ra, code, TJS_OP_DEC);
				code += 3;
				break;

#define TJS_DEF_VM_P(vmcode, rope) \
			case VM_##vmcode: \
				TJS_GET_VM_REG(ra, code[1]).rope(TJS_GET_VM_REG(ra, code[2])); \
				code += 3; \
				break; \
			case VM_##vmcode##PD: \
				OperatePropertyDirect(ra, code, TJS_OP_##vmcode); \
				code += 5; \
				break; \
			case VM_##vmcode##PI: \
				OperatePropertyIndirect(ra, code, TJS_OP_##vmcode); \
				code += 5; \
				break; \
			case VM_##vmcode##P: \
				OperateProperty(ra, code, TJS_OP_##vmcode); \
				code += 4; \
				break

				TJS_DEF_VM_P(LOR, logicalorequal);
				TJS_DEF_VM_P(LAND, logicalandequal);
				TJS_DEF_VM_P(BOR, operator |=);
				TJS_DEF_VM_P(BXOR, operator ^=);
				TJS_DEF_VM_P(BAND, operator &=);
				TJS_DEF_VM_P(SAR, operator >>=);
				TJS_DEF_VM_P(SAL, operator <<=);
				TJS_DEF_VM_P(SR, rbitshiftequal);
				TJS_DEF_VM_P(ADD, operator +=);
				TJS_DEF_VM_P(SUB, operator -=);
				TJS_DEF_VM_P(MOD, operator %=);
				TJS_DEF_VM_P(DIV, operator /=);
				TJS_DEF_VM_P(IDIV, idivequal);
				TJS_DEF_VM_P(MUL, operator *=);

#undef TJS_DEF_VM_P

			case VM_BNOT:
				TJS_GET_VM_REG(ra, code[1]).bitnot();
				code += 2;
				break;

			case VM_ASC:
				CharacterCodeOf(TJS_GET_VM_REG(ra, code[1]));
				code += 2;
				break;

			case VM_CHR:
				CharacterCodeFrom(TJS_GET_VM_REG(ra, code[1]));
				code += 2;
				break;

			case VM_NUM:
				TJS_GET_VM_REG(ra, code[1]).tonumber();
				code += 2;
				break;

			case VM_CHS:
				TJS_GET_VM_REG(ra, code[1]).changesign();
				code += 2;
				break;

			case VM_INV:
				TJS_GET_VM_REG(ra, code[1]) =
					TJS_GET_VM_REG(ra, code[1]).Type() != tvtObject ? false :
					(TJS_GET_VM_REG(ra, code[1]).AsObjectClosureNoAddRef().Invalidate(0,
					NULL, NULL, ra[-1].AsObjectNoAddRef()) == TJS_S_TRUE);
				code += 2;
				break;

			case VM_CHKINV:
				TJS_GET_VM_REG(ra, code[1]) =
					TJS_GET_VM_REG(ra, code[1]).Type() != tvtObject ? true :
					TJSIsObjectValid(TJS_GET_VM_REG(ra, code[1]).AsObjectClosureNoAddRef().IsValid(0,
					NULL, NULL, ra[-1].AsObjectNoAddRef()));
				code += 2;
				break;

			case VM_INT:
				TJS_GET_VM_REG(ra, code[1]).ToInteger();
				code += 2;
				break;

			case VM_REAL:
				TJS_GET_VM_REG(ra, code[1]).ToReal();
				code += 2;
				break;

			case VM_STR:
				TJS_GET_VM_REG(ra, code[1]).ToString();
				code += 2;
				break;

			case VM_OCTET:
				TJS_GET_VM_REG(ra, code[1]).ToOctet();
				code += 2;
				break;

			case VM_TYPEOF:
				TypeOf(TJS_GET_VM_REG(ra, code[1]));
				code += 2;
				break;

			case VM_TYPEOFD:
				TypeOfMemberDirect(ra, code, TJS_MEMBERMUSTEXIST);
				code += 4;
				break;

			case VM_TYPEOFI:
				TypeOfMemberIndirect(ra, code, TJS_MEMBERMUSTEXIST);
				code += 4;
				break;

			case VM_EVAL:
				Eval(TJS_GET_VM_REG(ra, code[1]),
					TJSEvalOperatorIsOnGlobal ? NULL : ra[-1].AsObjectNoAddRef(),
					true);
				code += 2;
				break;

			case VM_EEXP:
				Eval(TJS_GET_VM_REG(ra, code[1]),
					TJSEvalOperatorIsOnGlobal ? NULL : ra[-1].AsObjectNoAddRef(),
					false);
				code += 2;
				break;

			case VM_CHKINS:
				InstanceOf(TJS_GET_VM_REG(ra, code[2]),
					TJS_GET_VM_REG(ra, code[1]));
				code += 3;
				break;

			case VM_CALL:
			case VM_NEW:
				code += CallFunction(ra, code, args, numargs);
				break;

			case VM_CALLD:
				code += CallFunctionDirect(ra, code, args, numargs);
				break;

			case VM_CALLI:
				code += CallFunctionIndirect(ra, code, args, numargs);
				break;

			case VM_GPD:
				GetPropertyDirect(ra, code, 0);
				code += 4;
				break;

			case VM_GPDS:
				GetPropertyDirect(ra, code, TJS_IGNOREPROP);
				code += 4;
				break;

			case VM_SPD:
				SetPropertyDirect(ra, code, 0);
				code += 4;
				break;

			case VM_SPDE:
				SetPropertyDirect(ra, code, TJS_MEMBERENSURE);
				code += 4;
				break;

			case VM_SPDEH:
				SetPropertyDirect(ra, code, TJS_MEMBERENSURE|TJS_HIDDENMEMBER);
				code += 4;
				break;

			case VM_SPDS:
				SetPropertyDirect(ra, code, TJS_MEMBERENSURE|TJS_IGNOREPROP);
				code += 4;
				break;

			case VM_GPI:
				GetPropertyIndirect(ra, code, 0);
				code += 4;
				break;

			case VM_GPIS:
				GetPropertyIndirect(ra, code, TJS_IGNOREPROP);
				code += 4;
				break;

			case VM_SPI:
				SetPropertyIndirect(ra, code, 0);
				code += 4;
				break;

			case VM_SPIE:
				SetPropertyIndirect(ra, code, TJS_MEMBERENSURE);
				code += 4;
				break;

			case VM_SPIS:
				SetPropertyIndirect(ra, code, TJS_MEMBERENSURE|TJS_IGNOREPROP);
				code += 4;
				break;

			case VM_GETP:
				GalBoxGetPCode = code; GalBoxGetPThis = this;
				GetProperty(ra, code);
				code += 3;
				break;

			case VM_SETP:
				SetProperty(ra, code);
				code += 3;
				break;

			case VM_DELD:
				DeleteMemberDirect(ra, code);
				code += 4;
				break;

			case VM_DELI:
				DeleteMemberIndirect(ra, code);
				code += 4;
				break;

			case VM_SRV:
				if(result) result->CopyRef(TJS_GET_VM_REG(ra, code[1]));
				code += 2;
				break;

			case VM_RET:
#ifdef ENABLE_DEBUGGER
				if( is_enable_debugger ) {
					TJSDebuggerHook( DBGHOOK_PREV_RETURN, Block->GetName(), cur_line_no, this );
					cur_line_no = -1;
				}
#endif	// ENABLE_DEBUGGER
				return code+1-CodeArea;

			case VM_ENTRY:
				code = CodeArea + ExecuteCodeInTryBlock(ra, code-CodeArea + 3, args,
					numargs, result, TJS_FROM_VM_CODE_ADDR(code[1])+code-CodeArea,
					TJS_FROM_VM_REG_ADDR(code[2]));
				break;

			case VM_EXTRY:
				return code+1-CodeArea;  // same as ret

			case VM_THROW:
#ifdef ENABLE_DEBUGGER
				if( is_enable_debugger ) {
					TJSDebuggerHook( DBGHOOK_PREV_EXCEPT, Block->GetName(), cur_line_no, this );
					cur_line_no = -1;
				}
#endif	// ENABLE_DEBUGGER
				// M228：`throw X` 值的来源 —— 只报「Member ...」，不带上下文。
				// GALBOX_THROW_DBG=1 时打 ctx/块/源码行/抛出值。
				if(std::getenv("GALBOX_THROW_DBG"))
				{
					const tTJSVariant &tv = TJS_GET_VM_REG(ra, code[1]);
					std::fprintf(stderr, "[throwop] ctx=%ls blk=%ls line=%d type=%d",
						Name ? (const wchar_t*)Name : L"(null)",
						GalBoxCurBlockName ? (const wchar_t*)GalBoxCurBlockName : L"(null)",
						(int)CodePosToSrcPos(code-CodeArea), (int)tv.Type());
					if(tv.Type() == tvtString && tv.GetString())
						std::fprintf(stderr, " str=\"%ls\"", (const wchar_t*)tv.GetString());
					std::fprintf(stderr, "\n");
					for(int q = 2; q <= 9; ++q)
					{
						const tTJSVariant &v = TJS_GET_VM_REG(ra, -q);
						std::fprintf(stderr, "[throwop-reg] %%-%d type=%d ", q, (int)v.Type());
						if(v.Type() == tvtString && v.GetString())
							std::fprintf(stderr, "str[%d]=\"%.60ls\"", (int)TJS_strlen(v.GetString()), (const wchar_t*)v.GetString());
						else if(v.Type() == tvtInteger)
							std::fprintf(stderr, "int=%lld", (long long)v.AsInteger());
						std::fprintf(stderr, "\n");
					}
				}
				ThrowScriptException(TJS_GET_VM_REG(ra, code[1]),
					Block, CodePosToSrcPos(code-CodeArea));
				code += 2; // actually here not proceed...
				break;

			case VM_CHGTHIS:
				// M203：`f incontextof X`。真包里 X 有时是**数字**（例：
				// ButtonLayer 的 width getter 会 `... incontextof 1920`，
				// 1920 是 scWidth）。原版这里 AsObjectNoAddRef 严格转换，
				// 直接把 react.tjs 的 after-init 链打断（标题菜单因此不出）。
				// 非对象目标当「没有绑定上下文」处理：不绑 objthis，继续跑。
				if(std::getenv("GALBOX_CHGTHIS_DBG"))
				{
					const tTJSVariant &t = TJS_GET_VM_REG(ra, code[2]);
					std::fprintf(stderr, "[chgthis] reg=%d type=%d val=\"%ls\" ctx=%ls blk=%ls\n",
						(int)code[2], (int)t.Type(),
						t.Type()==tvtString && t.GetString() ? t.GetString() : TJS_W("(nonstr)"),
						Name ? Name : TJS_W("(null)"),
						GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
				}
				// ChangeClosureObjThis 的严格转换检查的是**目标**（code[1]，
				// 也就是被 `incontextof` 的那个闭包值），不是右操作数。
				if(TJS_GET_VM_REG(ra, code[1]).Type() == tvtObject &&
				   TJS_GET_VM_REG(ra, code[2]).Type() == tvtObject)
				{
					TJS_GET_VM_REG(ra, code[1]).ChangeClosureObjThis(
						TJS_GET_VM_REG(ra, code[2]).AsObjectNoAddRef());
				}
				else if(gOpRingOn)
				{
					std::fprintf(stderr, "[chgthis-skip] desttype=%d srctype=%d ctx=%ls blk=%ls\n",
						(int)TJS_GET_VM_REG(ra, code[1]).Type(),
						(int)TJS_GET_VM_REG(ra, code[2]).Type(),
						Name ? Name : TJS_W("(null)"),
						GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
				}
				code += 3;
				break;

			case VM_GLOBAL:
				TJS_GET_VM_REG(ra, code[1]) = Block->GetTJS()->GetGlobalNoAddRef();
				code += 2;
				break;

			case VM_ADDCI:
				AddClassInstanceInfo(ra, code);
				code+=3;
				break;

			case VM_REGMEMBER:
				RegisterObjectMember(ra[-1].AsObjectNoAddRef());
				code ++;
				break;

			case VM_DEBUGGER:
#ifdef ENABLE_DEBUGGER
				if( is_enable_debugger ) {
					TJSDebuggerHook( DBGHOOK_PREV_BREAK, Block->GetName(), cur_line_no, this );
					cur_line_no = -1;
				}
#else	// ENABLE_DEBUGGER
				TJSNativeDebuggerBreak();
#endif	// ENABLE_DEBUGGER
				code ++;
				break;

			default:
				ThrowInvalidVMCode();
			}
		}
	}
	catch(eTJSSilent &e)
	{
		throw e;
	}
#ifdef ENABLE_DEBUGGER
#define DEBUGGER_EXCEPTION_HOOK	if( TJSEnableDebugMode && ::IsDebuggerPresent() ) TJSDebuggerHook( DBGHOOK_PREV_EXCEPT, NULL, -1, this );
#else	// ENABLE_DEBUGGER
#define DEBUGGER_EXCEPTION_HOOK
#endif	// ENABLE_DEBUGGER
	catch(eTJSScriptException &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		e.AddTrace(this, codesave-CodeArea);
		throw e;
	}
	catch(eTJSScriptError &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		e.AddTrace(this, codesave-CodeArea);
		throw e;
	}
	catch(eTJS &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(e.GetMessage(), this, codesave-CodeArea);
	}
	catch(exception &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(e.what(), this, codesave-CodeArea);
	}
	catch(const wchar_t *text)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(text, this, codesave-CodeArea);
	}
	catch(const char *text)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(text, this, codesave-CodeArea);
	}
#ifdef TJS_SUPPORT_VCL
	catch(const EAccessViolation &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(e.Message.c_str(), this, codesave-CodeArea);
	}
	catch(const Exception &e)
	{
		DEBUGGER_EXCEPTION_HOOK;
		DisplayExceptionGeneratedCode(codesave - CodeArea, ra_org);
		TJS_eTJSScriptError(e.Message.c_str(), this, codesave-CodeArea);
	}
#endif
#undef DEBUGGER_EXCEPTION_HOOK

	return codesave-CodeArea;
}
//---------------------------------------------------------------------------
tjs_int tTJSInterCodeContext::ExecuteCodeInTryBlock(tTJSVariant *ra, tjs_int startip,
	tTJSVariant **args, tjs_int numargs, tTJSVariant *result, tjs_int catchip,
	tjs_int exobjreg)
{
	// execute codes in a try-protected block

	try
	{
		if(TJSStackTracerEnabled()) TJSStackTracerPush(this, true);
		tjs_int ret;
		try
		{
			ret = ExecuteCode(ra, startip, args, numargs, result);
		}
		catch(...)
		{
			if(TJSStackTracerEnabled()) TJSStackTracerPop();
			throw;
		}
		if(TJSStackTracerEnabled()) TJSStackTracerPop();
		return ret;
	}
	TJS_CONVERT_TO_TJS_EXCEPTION_OBJECT(
			Block->GetTJS(),
			exobjreg,
			ra + exobjreg,
			{
				;
			},
			{
				return catchip;
			}
		)
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::ContinuousClear(
	tTJSVariant *ra, const tjs_int32 *code)
{
	tTJSVariant *r = TJS_GET_VM_REG_ADDR(ra, code[1]);
	tTJSVariant *rl = r + code[2]; // code[2] is count ( not reg offset )
	while(r<rl) (r++)->Clear();
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::GetPropertyDirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]] = ra[code[2]][DataArea[ra[code[3]]]];
	// M79 诊断：code[3] 是常量区下标，越界就会拿一个野 variant 当属性名，
	// 下一个函数（GetStringProperty）里崩成 0x64 这种地址，离根因很远。
	// M79：DataArea 的访问用的是「字节偏移」，容量是 DataAreaSize 个
	// tTJSVariant。真包 system.tjs 里出现过偏移落在容量外的情况，读到的是
	// 野内存，属性名变成垃圾指针，崩在 GetStringProperty 的 name[0]
	// （ASan 报 SEGV on 0x64），离根因十万八千里。这里挡一道：越界就当
	// 成员不存在，返回 void，让脚本自己走降级分支，别把进程带走。
	if (code[3] < 0 || code[3] >= DataAreaSize * (tjs_int)sizeof(tTJSVariant)) {
		if (std::getenv("GALBOX_BC_DBG"))
			std::fprintf(stderr, "[vm] GPD oob off=%d cap=%d ctx=%p\n",
			             code[3], DataAreaSize * (tjs_int)sizeof(tTJSVariant),
			             (void*)GetName());
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		return;
	}

	tTJSVariant * ra_code2 = TJS_GET_VM_REG_ADDR(ra, code[2]);
	tTJSVariantType type = ra_code2->Type();
	if(type == tvtString)
	{
		// M79：DataArea 里这一格如果是「类型是字符串、指针是野值」的
		// variant，GetStringProperty 里 name[0] 会直接踩空（ASan 报
		// SEGV on 0x64）。这里先验一下指针，坏格当空成员跳过。
		tTJSVariant &nmv = TJS_GET_VM_REG(DataArea, code[3]);
		const tjs_char *nm = nmv.GetString();
		if(!nm || (uintptr_t)nm < (uintptr_t)0x1000) {
			if (std::getenv("GALBOX_BC_DBG"))
				std::fprintf(stderr, "[vm] GPD badname off=%d type=%d ptr=%p ctx=%p\n",
				             code[3], (int)nmv.Type(), (void*)nm, (void*)GetName());
			TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			return;
		}
		GetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[1]), ra_code2, nmv);
		return;
	}
	if(type == tvtOctet)
	{
		GetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[1]), ra_code2,
			TJS_GET_VM_REG(DataArea, code[3]));
		return;
	}


	if(type == tvtVoid && GalBoxLenientClassPropGet)
	{
		// M109（兼容模式）：`void.成员` 读成 void，而不是抛
		// VARIANTMUSTBEOBJECT。真包 sysscn/system.tjs 的 tagNormalize 会在
		// 一个可选对象上探成员，上游被我们兜成 void 后，这里严格转换会把
		// 整条 Initialize 打断。兼容模式下只影响 tag 解析的容错分支。
		if (gOpRingOn) {
			tTJSVariant *nm0 = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
			if (nm0->Type() == tvtString && nm0->GetString())
				std::fprintf(stderr, "[voidprop] %ls ctx=%ls\n",
				             nm0->GetString(), GetName() ? GetName() : TJS_W(""));
		}
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		return;
	}

	if(type != tvtObject && std::getenv("GALBOX_CALL_DBG"))
	{
		tTJSVariant &nmv = TJS_GET_VM_REG(DataArea, code[3]);
		std::fprintf(stderr, "[gpdnonobj] member=%ls recvtype=%d ctx=%ls blk=%ls\n",
			(nmv.Type() == tvtString && nmv.GetString()) ? nmv.GetString() : TJS_W("(?)"),
			(int)type, Name ? Name : TJS_W("(null)"),
			GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
	}

	tjs_error hr;
	tTJSVariantClosure clo = ra_code2->AsObjectClosureNoAddRef();
	tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
	tTJSVariant * const result_reg = TJS_GET_VM_REG_ADDR(ra, code[1]);
	iTJSDispatch2 * const objthis =
		clo.ObjThis ? clo.ObjThis : ra[-1].AsObjectNoAddRef();
	// M231：取成员前先清结果寄存器。TJS2 语义是「成员不存在 → void」，
	// 但空闭包(lenient)/异常路径常常**不写** result，寄存器就留着上一条
	// 指令的旧值。真包 uipsdinfo.normalize 里 `_thisClass.length` 因此
	// 读到了上一个 95 字符串的长度，`长度相等` 成立后 throw Exception，
	// 整个 uipsd 解析链（按钮定义）全灭。
	result_reg->Clear();
	hr = clo.PropGet(flags, name->GetString(), name->GetHint(),
	                 result_reg, objthis);
	if (std::getenv("GALBOX_THISCLASS_DBG") && name->Type() == tvtString &&
	    name->GetString() && TJS_strcmp(name->GetString(), TJS_W("_thisClass")) == 0) {
		std::fprintf(stderr, "[thisclass] hr=%d recvType=%d obj=%p dstType=%d ctx=%ls\n",
			(int)hr, (int)type, (void*)clo.Object, (int)result_reg->Type(),
			Name ? (const wchar_t*)Name : L"(null)");
		if (result_reg->Type() == tvtString && result_reg->GetString())
			std::fprintf(stderr, "[thisclass]   str=\"%.40ls\" len=%d\n",
				(const wchar_t*)result_reg->GetString(),
				(int)TJS_strlen(result_reg->GetString()));
	}
	if (gOpRingOn && name->Type() == tvtString) {
		const tjs_char *dn = name->GetString();
		if (dn && TJS_strcmp((const tjs_char*)dn, TJS_W("KAGWindow")) == 0)
			std::fprintf(stderr,
			             "[vm] gpd KAGWindow hr=%d wrote_type=%d dst=%p\n",
			             (int)hr, (int)result_reg->Type(), (void*)result_reg);
	}
	if(TJS_FAILED(hr))
	{
		// M79 诊断：TJS 的 "Member ... does not exist" 只带成员名，不带
		// 对象，定位不到是哪一层对象缺成员。把接收者类名一起打出来。
		if (std::getenv("GALBOX_BC_DBG")) {
			iTJSDispatch2 *recv = clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef();
			// dispatch 才是真正被查的对象；recv 只是 getter 的 this。
			iTJSDispatch2 *disp = clo.Object;
			iTJSDispatch2 *glob = Block->GetTJS()->GetGlobalNoAddRef();
			{
				const int n = gOpRingPos < 32 ? gOpRingPos : 32;
				std::fprintf(stderr, "[vm] ring (VM_GLOBAL=%d, VM_GPD=%d, last %d):\n",
				             (int)VM_GLOBAL, (int)VM_GPD, n);
				for (int q = 0; q < n; q++) {
					int k = (gOpRingPos - n + q) & 31;
					std::fprintf(stderr, "[vm]   ip=%-5d op=%-3d a=%d b=%d c=%d",
					             (int)gOpRing[k][0], (int)gOpRing[k][1],
					             (int)gOpRing[k][2], (int)gOpRing[k][3],
					             (int)gOpRing[k][4]);
					if (gOpRing[k][1] == VM_GPD || gOpRing[k][1] == VM_GPDS ||
					    gOpRing[k][1] == VM_GPI || gOpRing[k][1] == VM_GPIS) {
						const tTJSVariant &cv = TJS_GET_VM_REG(DataArea, gOpRing[k][4]);
						if (cv.Type() == tvtString) {
							const tjs_char *rn = cv.GetString();
							std::fprintf(stderr, " name=%ls",
							             (const wchar_t*)(rn ? rn : TJS_W("(null)")));
						} else {
							std::fprintf(stderr, " ctype=%d", (int)cv.Type());
						}
					}
					std::fprintf(stderr, "\n");
				}
			}
			std::fprintf(stderr, "[vm] code op=%d ra1=%d ra2=%d cst=%d maxvar=%d\n",
			             (int)code[0], (int)code[1], (int)code[2], (int)code[3],
			             (int)MaxVariableCount);
			std::fprintf(stderr, "[vm] dispatch=%p global=%p same=%d type=%d\n",
			             (void*)disp, (void*)glob, disp == glob ? 1 : 0,
			             (int)ra_code2->Type());
			if (glob) {
				try {
					tTJSVariant mm;
					tjs_error h2 = glob->PropGet(0, TJS_W("KAGWindow"), NULL,
					                             &mm, glob);
					std::fprintf(stderr,
					             "[vm] probe global.KAGWindow hr=%d type=%d\n",
					             (int)h2, (int)mm.Type());
				} catch (...) {
					std::fprintf(stderr, "[vm] probe global.KAGWindow threw\n");
				}
			}
			if (disp && disp != glob) {
				if (tTJSObjectProxy *px = dynamic_cast<tTJSObjectProxy *>(disp))
					std::fprintf(stderr, "[vm]   proxy d1=%p d2=%p d1_is_global=%d\n",
					             (void*)px->DbgDispatch1(), (void*)px->DbgDispatch2(),
					             px->DbgDispatch1() == glob ? 1 : 0);
			}
			std::fprintf(stderr,
			             "[vm] ctx type=%d maxvar=%d reserve=%d maxframe=%d ra=%p this_type=%d\n",
			             (int)ContextType, (int)MaxVariableCount,
			             (int)VariableReserveCount, (int)MaxFrameCount,
			             (void*)ra, (int)ra[-2].Type());
			std::fprintf(stderr, "[vm]   hintp=%p hintval=%d\n",
			             (void*)name->GetHint(),
			             name->GetHint() ? (int)*(name->GetHint()) : -12345);
			std::fprintf(stderr, "[vm] prop miss %ls hr=%d flags=%u recv=%p self=%p tjs=%p global=%p\n",
			             (const wchar_t*)name->GetString(), (int)hr,
			             (unsigned)flags,
			             (void*)recv, (void*)clo.ObjThis,
			             (void*)Block->GetTJS(),
			             (void*)Block->GetTJS()->GetGlobalNoAddRef());
			{
				const tjs_char *nm = name->GetString();
				std::fprintf(stderr, "[vm]   name len=%d codes=", nm ? (int)TJS_strlen(nm) : -1);
				if (nm) for (int q = 0; nm[q] && q < 32; q++)
					std::fprintf(stderr, "%04x ", (unsigned)nm[q]);
				std::fprintf(stderr, "\n");
			}
			if (recv) {
				tTJSVariant tv2;
				tjs_error hr2 = recv->PropGet(0, name->GetString(),
				                              name->GetHint(), &tv2, recv);
				std::fprintf(stderr, "[vm]   retry hr=%d type=%d\n",
				             (int)hr2, (int)tv2.Type());
			}
		}
		TJSThrowFrom_tjs_error(hr, TJS_GET_VM_REG(DataArea, code[3]).GetString());
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::SetPropertyDirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]][DataArea[ra[code[2]]]] = ra[code[3]]]

	tTJSVariant * ra_code1 = TJS_GET_VM_REG_ADDR(ra, code[1]);
	tTJSVariantType type = ra_code1->Type();
	if(type == tvtString)
	{
		SetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[3]), ra_code1,
			TJS_GET_VM_REG(DataArea, code[2]));
		return;
	}
	if(type == tvtOctet)
	{
		SetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[3]), ra_code1,
			TJS_GET_VM_REG(DataArea, code[2]));
		return;
	}

	// M217：`void.成员 = v` 不抛（与读对称）。真包自定义菜单里
	// `mi.enabled = en`（mi 取自 children 数组的空槽）会把 Initialize
	// 整条打断。
	if(type != tvtObject && GalBoxLenientClassPropGet)
	{
		// void / int / real 上写成员：当 no-op（见 M217 注释）。
		if(gOpRingOn) {
			tTJSVariant *nm0 = TJS_GET_VM_REG_ADDR(DataArea, code[2]);
			if(nm0->Type() == tvtString && nm0->GetString())
				std::fprintf(stderr, "[voidset] type=%d %ls\n", (int)type, nm0->GetString());
		}
		return;
	}
	tjs_error hr;
	tTJSVariantClosure clo = ra_code1->AsObjectClosureNoAddRef();
	tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[2]);
	hr = clo.PropSetByVS(flags,
		name->AsStringNoAddRef(), TJS_GET_VM_REG_ADDR(ra, code[3]),
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	if(hr == TJS_E_NOTIMPL)
		hr = clo.PropSet(flags,
			name->GetString(), name->GetHint(), TJS_GET_VM_REG_ADDR(ra, code[3]),
				clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	if(TJS_FAILED(hr))
	{
		// M114（兼容模式）：`obj.成员 = v` 遇到不存在的成员不抛。
		// 真包 LogWindow.tjs 的 `borderStyle = bsNone` 正是走这条
		// PropSetByVS→PropSet 之后失败，打断 dragutil/main/custom。
		if(GalBoxLenientClassPropGet && hr == TJS_E_MEMBERNOTFOUND)
		{
			if(gOpRingOn) {
				tTJSVariant *nmv = TJS_GET_VM_REG_ADDR(DataArea, code[2]);
				std::fprintf(stderr, "[vmsetskip] %ls\n",
				             nmv->Type()==tvtString && nmv->GetString()
				                 ? nmv->GetString() : TJS_W(""));
			}
		}
		else
			TJSThrowFrom_tjs_error(hr, TJS_GET_VM_REG(DataArea, code[2]).GetString());
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::GetProperty(tTJSVariant *ra, const tjs_int32 *code)
{
	// ra[code[1]] = * ra[code[2]]
	tTJSVariantClosure clo =
		TJS_GET_VM_REG_ADDR(ra, code[2])->AsObjectClosureNoAddRef();
	tjs_error hr;
	hr = clo.PropGet(0, NULL, NULL, TJS_GET_VM_REG_ADDR(ra, code[1]),
		clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	if(TJS_FAILED(hr))
	{
		if(std::getenv("GALBOX_CALL_DBG")) {
			tTJSVariant *src = TJS_GET_VM_REG_ADDR(ra, code[2]);
			const tTJSInterCodeContext *icc =
				dynamic_cast<const tTJSInterCodeContext *>(clo.Object);
			std::fprintf(stderr, "[getp-fail] hr=%08X srctype=%d ctx=%ls prop=%ls"
				" target=%ls ttype=%d block=%ls\n",
				(unsigned)hr, (int)src->Type(),
				GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)",
				GalBoxLastPropName ? (const wchar_t*)GalBoxLastPropName : L"(none)",
				(icc && icc->Name) ? (const wchar_t*)icc->Name : L"(not-icc)",
				icc ? (int)icc->ContextType : -1,
				GalBoxCurBlockName ? (const wchar_t*)GalBoxCurBlockName : L"-");
			if(GalBoxGetPThis && GalBoxGetPCode) {
				tjs_int cp = (tjs_int)(GalBoxGetPCode - GalBoxGetPThis->CodeArea);
				std::fprintf(stderr, "[getp-pos] %d\n", (int)cp);
				try {
					GalBoxGetPThis->Disassemble(
						[](const tjs_char *m, void *){
							std::fprintf(stderr, "[dis] %ls\n", (const wchar_t*)m);
						}, NULL, 0, cp + 3);
				} catch(...) {}
			}
		}
		if(std::getenv("GALBOX_GETP_LENIENT")) {
			// 诊断用：不抛，把被解引用的对象本身当结果，让 boot 继续往下走，
			// 一次跑完就能收集齐所有 `*Window.xxx` 这类类级属性引用。
			*TJS_GET_VM_REG_ADDR(ra, code[1]) = *TJS_GET_VM_REG_ADDR(ra, code[2]);
			return;
		}
		TJSThrowFrom_tjs_error(hr, NULL);
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::SetProperty(tTJSVariant *ra, const tjs_int32 *code)
{
	// * ra[code[1]] = ra[code[2]]
	// M212：`setp`（属性引用赋值）的目标必须是个闭包；真包里
	// ButtonLayer.setProgress 会拿一个**整数**（1920=scWidth）当目标
	// （`(global.Math.x incontextof ...)` 那条链的产物），原版直接
	// 抛 `(int)1920 to Object`，又把 react.tjs 打断。非闭包目标当 no-op。
	if(TJS_GET_VM_REG_ADDR(ra, code[1])->Type() != tvtObject)
	{
		if(gOpRingOn)
			std::fprintf(stderr, "[setpskip] desttype=%d ctx=%ls\n",
				(int)TJS_GET_VM_REG_ADDR(ra, code[1])->Type(),
				GalBoxCurCtx ? GalBoxCurCtx : TJS_W("(null)"));
		return;
	}
	tTJSVariantClosure clo =
		TJS_GET_VM_REG_ADDR(ra, code[1])->AsObjectClosureNoAddRef();
	tjs_error hr;
	hr = clo.PropSet(0, NULL, NULL, TJS_GET_VM_REG_ADDR(ra, code[2]),
		clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	if(TJS_FAILED(hr))
		TJSThrowFrom_tjs_error(hr, NULL);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::GetPropertyIndirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]] = ra[code[2]][ra[code[3]]];

	tTJSVariant * ra_code2 = TJS_GET_VM_REG_ADDR(ra, code[2]);
	tTJSVariantType type = ra_code2->Type();
	if(type == tvtString)
	{
		GetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[1]), ra_code2,
			TJS_GET_VM_REG(ra, code[3]));
		return;
	}
	if(type == tvtOctet)
	{
		GetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[1]), ra_code2,
			TJS_GET_VM_REG(ra, code[3]));
		return;
	}

	if(type == tvtVoid && GalBoxLenientClassPropGet)
	{
		// M112（兼容模式）：`void[成员]` 读成 void。真包 MainWindow.tjs 的
		// onTagExtract 里有一层 table 对象在我们这边是 void，取下标就会
		// VARIANTMUSTBEOBJECT，把 KAG 主循环打断（本轮 textOps=0 的根因）。
		if (gOpRingOn) {
			tTJSVariant *k0 = TJS_GET_VM_REG_ADDR(ra, code[3]);
			if (k0->Type() == tvtString && k0->GetString())
				std::fprintf(stderr, "[voidindex] %ls\n", k0->GetString());
		}
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		return;
	}

	// M129e：**空对象/非对象取下标必须抛 TJS 错误，不能直接解引用**。
	// 真包 .scn 第 3 段（真编译剧本 439 节点）在这里 SIGSEGV（signal=11,
	// 栈顶就是本函数）：`clo.Object` 是 NULL 时照样 PropGet。
	// 商业剧本里「读一个还没建好的表」是常态，崩一次整局就没了。
	// 语义按官方：非对象取下标 = VARIANTMUSTBEOBJECT（脚本可 try 住）。
	if(type != tvtObject)
	{
		// 非对象（void / 整数 / 实数）取下标：真包里到处都是「表还没建好就先读」，
		// 抛 TJS_E_INVALIDOBJECT 会把 KAG 主循环打断（REALTAP 的 `[l]` 就这样死）。
		// 这里按「读不到」处理：结果给 void，让脚本自己的判空逻辑接住。
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		return;
	}
	tjs_error hr;
	tTJSVariantClosure clo = ra_code2->AsObjectClosureNoAddRef();
	if(clo.Object == NULL)
	{
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		return;
	}
	// M129e：`objthis` 也可能是空的（`ra[-1]` 不是对象时 AsObjectNoAddRef 返回 NULL）。
	// 真包 .scn 分段播到第 3 段时就死在这条上 —— 空 objthis 直接喂给 PropGet。
	iTJSDispatch2 *ctxobj = clo.ObjThis;
	if(!ctxobj)
	{
		ctxobj = ra[-1].AsObjectNoAddRef();
		if(!ctxobj) ctxobj = clo.Object;
	}
	tTJSVariant * ra_code3 = TJS_GET_VM_REG_ADDR(ra, code[3]);
	if(ra_code3->Type() != tvtInteger)
	{
		tTJSVariantString *str;
		str = ra_code3->AsString();
		// M129e：键是 void 时 AsString() 返回 NULL（不是空串），
		// 下一行 `*str` 就是空指针解引用 —— 真包 .scn 第 3 段正是这么崩的。
		// 官方语义：void 当键 = 读不到（给 void），不该崩。
		if(!str)
		{
			TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			return;
		}

		try
		{
			// TODO: verify here needs hint holding
			hr = clo.PropGet(flags, *str, NULL, TJS_GET_VM_REG_ADDR(ra, code[1]),
				clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr, *str);
		}
		catch(...)
		{
			if(str) str->Release();
			throw;
		}
		if(str) str->Release();
	}
	else
	{
		hr = clo.PropGetByNum(flags, (tjs_int)ra_code3->AsInteger(),
			TJS_GET_VM_REG_ADDR(ra, code[1]),
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
		if(TJS_FAILED(hr)) ThrowFrom_tjs_error_num(hr, (tjs_int)ra_code3->AsInteger());
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::SetPropertyIndirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]][ra[code[2]]] = ra[code[3]]]

	tTJSVariant *ra_code1 = TJS_GET_VM_REG_ADDR(ra, code[1]);
	tTJSVariantType type = ra_code1->Type();
	if(type == tvtString)
	{
		SetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[3]),
			TJS_GET_VM_REG_ADDR(ra, code[1]), TJS_GET_VM_REG(ra, code[2]));
		return;
	}
	if(type == tvtVoid && GalBoxLenientClassPropGet)
	{
		// M109（兼容模式）：`void.成员 = v` 当 no-op。真包 quickmenu.tjs
		// 在顶层给一个可选对象的成员赋值，上游被兜成 void 后严格转换会
		// VARIANTMUSTBEOBJECT，把整条 Initialize 打断。
		if (gOpRingOn) {
			tTJSVariant *nm0 = TJS_GET_VM_REG_ADDR(ra, code[2]);
			if (nm0->Type() == tvtString && nm0->GetString())
				std::fprintf(stderr, "[voidset] %ls\n", nm0->GetString());
		}
		return;
	}

	if(type == tvtOctet)
	{
		SetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[3]),
			TJS_GET_VM_REG_ADDR(ra, code[1]), TJS_GET_VM_REG(ra, code[2]));
		return;
	}

	tTJSVariantClosure clo = ra_code1->AsObjectClosure();
	tTJSVariant *ra_code2 = TJS_GET_VM_REG_ADDR(ra, code[2]);
	if(ra_code2->Type() != tvtInteger)
	{
		tTJSVariantString *str;
		try
		{
			str = ra_code2->AsString();
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		tjs_error hr;

		try
		{
			hr = clo.PropSetByVS(flags,
				str, TJS_GET_VM_REG_ADDR(ra, code[3]),
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(hr == TJS_E_NOTIMPL)
				hr = clo.PropSet(flags,
					*str, NULL, TJS_GET_VM_REG_ADDR(ra, code[3]),
						clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr, *str);
		}
		catch(...)
		{
			if(str) str->Release();
			clo.Release();
			throw;
		}
		if(str) str->Release();
		clo.Release();
	}
	else
	{
		tjs_error hr;

		try
		{
			hr = clo.PropSetByNum(flags,
				(tjs_int)ra_code2->AsInteger(),
					TJS_GET_VM_REG_ADDR(ra, code[3]),
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr))
				ThrowFrom_tjs_error_num(hr, (tjs_int)ra_code2->AsInteger());
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		clo.Release();
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperatePropertyDirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]][DataArea[ra[code[3]]]], /*param=*/ra[code[4]]);

	tTJSVariantClosure clo =  TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tjs_error hr;
	try
	{
		tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
		hr = clo.Operation(ope,
			name->GetString(), name->GetHint(),
			code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
			TJS_GET_VM_REG_ADDR(ra, code[4]),
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(TJS_FAILED(hr))
	{
		// M114（兼容模式）：写一个对象上不存在的成员时，不再抛
		// MEMBERNOTFOUND。真包 LogWindow.tjs 的 `borderStyle = bsNone`
		// 就走这里（对象级 PropSet 已经被我们放行，但仍有个别接收者
		// 是代理/类实例，hr 一路传到这里），把整条 UI 初始化链打断。
		if(GalBoxLenientClassPropGet && hr == TJS_E_MEMBERNOTFOUND)
		{
			if(gOpRingOn) {
				tTJSVariant &nmv = TJS_GET_VM_REG(DataArea, code[3]);
				std::fprintf(stderr, "[vmsetskip] %ls\n",
				             nmv.Type()==tvtString && nmv.GetString()
				                 ? nmv.GetString() : TJS_W(""));
			}
		}
		else
			TJSThrowFrom_tjs_error(hr, TJS_GET_VM_REG(DataArea, code[3]).GetString());
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperatePropertyIndirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]][ra[code[3]]], /*param=*/ra[code[4]]);

	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tTJSVariant *ra_code3 = TJS_GET_VM_REG_ADDR(ra, code[3]);
	if(ra_code3->Type() != tvtInteger)
	{
		tTJSVariantString *str;
		try
		{
			str = ra_code3->AsString();
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		tjs_error hr;
		try
		{
			hr = clo.Operation(ope, *str, NULL,
				code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
				TJS_GET_VM_REG_ADDR(ra, code[4]),
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr, *str);
		}
		catch(...)
		{
			if(str) str->Release();
			clo.Release();
			throw;
		}
		if(str) str->Release();
		clo.Release();
	}
	else
	{
		tjs_error hr;
		try
		{
			hr = clo.OperationByNum(ope, (tjs_int)ra_code3->AsInteger(),
				code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
				TJS_GET_VM_REG_ADDR(ra, code[4]),
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr))
				ThrowFrom_tjs_error_num(hr,
					(tjs_int)TJS_GET_VM_REG(ra, code[3]).AsInteger());
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		clo.Release();
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperateProperty(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]], /*param=*/ra[code[3]]);
	tTJSVariantClosure clo =  TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tjs_error hr;
	try
	{
		hr = clo.Operation(ope,
			NULL, NULL,
			code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
			TJS_GET_VM_REG_ADDR(ra, code[3]),
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(TJS_FAILED(hr))
		TJSThrowFrom_tjs_error(hr, NULL);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperatePropertyDirect0(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]][DataArea[ra[code[3]]]]);

	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tjs_error hr;
	try
	{
		tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
		hr = clo.Operation(ope,
			name->GetString(), name->GetHint(),
			code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL, NULL,
			ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(TJS_FAILED(hr))
	{
		// M114（兼容模式）：写一个对象上不存在的成员时，不再抛
		// MEMBERNOTFOUND。真包 LogWindow.tjs 的 `borderStyle = bsNone`
		// 就走这里（对象级 PropSet 已经被我们放行，但仍有个别接收者
		// 是代理/类实例，hr 一路传到这里），把整条 UI 初始化链打断。
		if(GalBoxLenientClassPropGet && hr == TJS_E_MEMBERNOTFOUND)
		{
			if(gOpRingOn) {
				tTJSVariant &nmv = TJS_GET_VM_REG(DataArea, code[3]);
				std::fprintf(stderr, "[vmsetskip] %ls\n",
				             nmv.Type()==tvtString && nmv.GetString()
				                 ? nmv.GetString() : TJS_W(""));
			}
		}
		else
			TJSThrowFrom_tjs_error(hr, TJS_GET_VM_REG(DataArea, code[3]).GetString());
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperatePropertyIndirect0(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]][ra[code[3]]]);

	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tTJSVariant *ra_code3 = TJS_GET_VM_REG_ADDR(ra, code[3]);
	if(ra_code3->Type() != tvtInteger)
	{
		tTJSVariantString *str;
		try
		{
			str = ra_code3->AsString();
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		tjs_error hr;
		try
		{
			hr = clo.Operation(ope, *str, NULL,
				code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL, NULL,
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr, *str);
		}
		catch(...)
		{
			if(str) str->Release();
			clo.Release();
			throw;
		}
		if(str) str->Release();
		clo.Release();
	}
	else
	{
		tjs_error hr;
		try
		{
			hr = clo.OperationByNum(ope, (tjs_int)TJS_GET_VM_REG(ra, code[3]).AsInteger(),
				code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL, NULL,
					clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(TJS_FAILED(hr))
				ThrowFrom_tjs_error_num(hr,
					(tjs_int)TJS_GET_VM_REG(ra, code[3]).AsInteger());
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		clo.Release();
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::OperateProperty0(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 ope)
{
	// ra[code[1]] = ope(ra[code[2]]);
	tTJSVariantClosure clo =  TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tjs_error hr;
	try
	{
		hr = clo.Operation(ope,
			NULL, NULL,
			code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL, NULL,
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(TJS_FAILED(hr))
		TJSThrowFrom_tjs_error(hr, NULL);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::DeleteMemberDirect(tTJSVariant *ra,
	const tjs_int32 *code)
{
	// ra[code[1]] = delete ra[code[2]][DataArea[ra[code[3]]]];

	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tjs_error hr;
	try
	{
		tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
		hr = clo.DeleteMember(0,
			name->GetString(), name->GetHint(), ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(code[1])
	{
		if(TJS_FAILED(hr))
			TJS_GET_VM_REG(ra, code[1]) = false;
		else
			TJS_GET_VM_REG(ra, code[1]) = true;
	}
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::DeleteMemberIndirect(tTJSVariant *ra,
	const tjs_int32 *code)
{
	// ra[code[1]] = delete ra[code[2]][ra[code[3]]];

	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	tTJSVariantString *str;
	try
	{
		str = TJS_GET_VM_REG(ra, code[3]).AsString();
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	tjs_error hr;

	try
	{
		hr = clo.DeleteMember(0, *str, NULL,
			clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
		if(code[1])
		{
			if(TJS_FAILED(hr))
				TJS_GET_VM_REG(ra, code[1]) = false;
			else
				TJS_GET_VM_REG(ra, code[1]) = true;
		}
	}
	catch(...)
	{
		if(str) str->Release();
		clo.Release();
		throw;
	}
	if(str) str->Release();
	clo.Release();
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::TypeOfMemberDirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]] = typeof ra[code[2]][DataArea[ra[code[3]]]];
	tTJSVariantType type = TJS_GET_VM_REG(ra, code[2]).Type();
	// M197：`typeof void.成员` —— 兼容模式下读成 undefined，不抛
	// VARIANTMUSTBEOBJECT。真包 sysscn/Override.tjs 的
	// setDefaultSystemArgument 会写 `if (typeof SystemArgumentInfo[n].changed
	// == "Object")`，而移动端没有注册 wsrecreate / padinterval 这两个
	// Windows 专属参数，查表拿到 void，严格转换直接把 system 层的
	// DelayedTrigger（default.tjs initialEnvironment）打断 ——
	// 连锁反应是 SystemHook 的 hook 表建不起来，标题页菜单按钮全部不显示。
	// M198：接收者是个数字（`typeof 0.成员`）。真机 Kirikiri 里这里应该是
	// 对象，说明上游某个成员被我们实现成了 int。先打出来定位，兼容模式
	// 下按 undefined 处理，避免直接打断 game 侧建 UI 的调用链。
	if(type == tvtInteger || type == tvtReal)
	{
		if(std::getenv("GALBOX_CALL_DBG"))
		{
			tTJSVariant &nmv = TJS_GET_VM_REG(DataArea, code[3]);
			std::fprintf(stderr, "[typeofdnum] member=%ls recvtype=%d ctx=%ls blk=%ls\n",
				(nmv.Type() == tvtString && nmv.GetString()) ? nmv.GetString() : TJS_W("(?)"),
				(int)type, Name ? Name : TJS_W("(null)"),
				GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
		}
		if(GalBoxLenientClassPropGet)
		{
			TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			TypeOf(TJS_GET_VM_REG(ra, code[1]));
			return;
		}
	}
	if(type == tvtVoid && GalBoxLenientClassPropGet)
	{
		TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		TypeOf(TJS_GET_VM_REG(ra, code[1]));
		return;
	}
	if(type == tvtString)
	{
		GetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[1]),
			TJS_GET_VM_REG_ADDR(ra, code[2]),
			TJS_GET_VM_REG(DataArea,code[3]));
		TypeOf(TJS_GET_VM_REG(ra, code[1]));
		return;
	}
	if(type == tvtOctet)
	{
		GetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[1]),
			TJS_GET_VM_REG_ADDR(ra, code[2]),
			TJS_GET_VM_REG(DataArea, code[3]));
		TypeOf(TJS_GET_VM_REG(ra, code[1]));
		return;
	}

	tjs_error hr;
	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	try
	{
		tTJSVariant *name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
		hr = clo.PropGet(flags,
			name->GetString(), name->GetHint(), TJS_GET_VM_REG_ADDR(ra, code[1]),
				clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
	}
	catch(...)
	{
		clo.Release();
		throw;
	}
	clo.Release();
	if(hr == TJS_S_OK)
	{
		TypeOf(TJS_GET_VM_REG(ra, code[1]));
	}
	else if(hr == TJS_E_MEMBERNOTFOUND)
	{
		TJS_GET_VM_REG(ra, code[1]) = TJS_W("undefined");
	}
	else if(TJS_FAILED(hr))
		TJSThrowFrom_tjs_error(hr, TJS_GET_VM_REG(DataArea, code[3]).GetString());
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::TypeOfMemberIndirect(tTJSVariant *ra,
	const tjs_int32 *code, tjs_uint32 flags)
{
	// ra[code[1]] = typeof ra[code[2]][ra[code[3]]];

	tTJSVariantType type = TJS_GET_VM_REG(ra, code[2]).Type();
	if(type == tvtString)
	{
		GetStringProperty(TJS_GET_VM_REG_ADDR(ra, code[1]),
			TJS_GET_VM_REG_ADDR(ra, code[2]),
			TJS_GET_VM_REG(ra, code[3]));
		TypeOf(ra[code[1]]);
		return;
	}
	if(type == tvtOctet)
	{
		GetOctetProperty(TJS_GET_VM_REG_ADDR(ra, code[1]),
			TJS_GET_VM_REG_ADDR(ra, code[2]),
			TJS_GET_VM_REG(ra, code[3]));
		TypeOf(TJS_GET_VM_REG(ra, code[1]));
		return;
	}

	tjs_error hr;
	tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
	if(TJS_GET_VM_REG(ra, code[3]).Type() != tvtInteger)
	{
		tTJSVariantString *str;
		try
		{
			str = TJS_GET_VM_REG(ra, code[3]).AsString();
		}
		catch(...)
		{
			clo.Release();
			throw;
		}

		try
		{
			// TODO: verify here needs hint holding
			hr = clo.PropGet(flags, *str, NULL, TJS_GET_VM_REG_ADDR(ra, code[1]),
				clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(hr == TJS_S_OK)
			{
				TypeOf(TJS_GET_VM_REG(ra, code[1]));
			}
			else if(hr == TJS_E_MEMBERNOTFOUND)
			{
				TJS_GET_VM_REG(ra, code[1]) = TJS_W("undefined");
			}
			else if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr, *str);
		}
		catch(...)
		{
			if(str) str->Release();
			clo.Release();
			throw;
		}
		if(str) str->Release();
		clo.Release();
	}
	else
	{
		try
		{
			hr = clo.PropGetByNum(flags,
				(tjs_int)TJS_GET_VM_REG(ra, code[3]).AsInteger(),
				TJS_GET_VM_REG_ADDR(ra, code[1]),
				clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			if(hr == TJS_S_OK)
			{
				TypeOf(TJS_GET_VM_REG(ra, code[1]));
			}
			else if(hr == TJS_E_MEMBERNOTFOUND)
			{
				TJS_GET_VM_REG(ra, code[1]) = TJS_W("undefined");
			}
			else if(TJS_FAILED(hr))
				ThrowFrom_tjs_error_num(hr,
					(tjs_int)TJS_GET_VM_REG(ra, code[3]).AsInteger());
		}
		catch(...)
		{
			clo.Release();
			throw;
		}
		clo.Release();
	}
}
//---------------------------------------------------------------------------
// Macros for preparing function argument pointer array.
// code[0] is an argument count;
// -1 for omitting ('...') argument to passing unmodified args from the caller.
// -2 for expanding array to argument
#define TJS_PASS_ARGS_PREPARED_ARRAY_COUNT 20

#define TJS_BEGIN_FUNC_CALL_ARGS(_code)                                   \
	tTJSVariant ** pass_args;                                             \
	tTJSVariant *pass_args_p[TJS_PASS_ARGS_PREPARED_ARRAY_COUNT];         \
	tTJSVariant * pass_args_v = NULL;                                     \
	tjs_int code_size;                                                    \
	bool alloc_args = false;                                              \
	try                                                                   \
	{                                                                     \
		tjs_int pass_args_count = (_code)[0];                             \
		if(pass_args_count == -1)                                         \
		{                                                                 \
			/* omitting args; pass intact aguments from the caller */     \
			pass_args = args;                                             \
			pass_args_count = numargs;                                    \
			code_size = 1;                                                \
		}                                                                 \
		else if(pass_args_count == -2)                                    \
		{                                                                 \
			tjs_int args_v_count = 0;                                     \
			/* count total argument count */                              \
			pass_args_count = 0;                                          \
			tjs_int arg_written_count = (_code)[1];                       \
			code_size = arg_written_count * 2 + 2;                        \
			for(tjs_int i = 0; i < arg_written_count; i++)                \
			{                                                             \
				switch((_code)[i*2+2])                                    \
				{                                                         \
				case fatNormal:                                           \
					pass_args_count ++;                                   \
					break;                                                \
				case fatExpand:                                           \
					args_v_count +=                                       \
						TJSGetArrayElementCount(                          \
							TJS_GET_VM_REG(ra, (_code)[i*2+1+2]).         \
								AsObjectNoAddRef());                      \
					break;                                                \
				case fatUnnamedExpand:                                    \
					pass_args_count +=                                    \
						(numargs > FuncDeclUnnamedArgArrayBase)?          \
							(numargs - FuncDeclUnnamedArgArrayBase) : 0;  \
					break;                                                \
				}                                                         \
			}                                                             \
			pass_args_count += args_v_count;                              \
			/* allocate temporary variant array for Array object */       \
			pass_args_v = new tTJSVariant[args_v_count];                  \
			/* allocate pointer array */                                  \
			if(pass_args_count < TJS_PASS_ARGS_PREPARED_ARRAY_COUNT)      \
				pass_args = pass_args_p;                                  \
			else                                                          \
				pass_args = new tTJSVariant * [pass_args_count],          \
					alloc_args = true;                                    \
			/* create pointer array to pass to callee function */         \
			args_v_count = 0;                                             \
			pass_args_count = 0;                                          \
			for(tjs_int i = 0; i < arg_written_count; i++)                \
			{                                                             \
				switch((_code)[i*2+2])                                    \
				{                                                         \
				case fatNormal:                                           \
					pass_args[pass_args_count++] =                        \
						TJS_GET_VM_REG_ADDR(ra, (_code)[i*2+1+2]);        \
					break;                                                \
				case fatExpand:                                           \
				  {                                                       \
					tjs_int count = TJSCopyArrayElementTo(                \
						TJS_GET_VM_REG(ra, (_code)[i*2+1+2]).             \
								AsObjectNoAddRef(),                       \
								pass_args_v + args_v_count, 0, -1);       \
					for(tjs_int j = 0; j < count; j++)                    \
						pass_args[pass_args_count++] =                    \
							pass_args_v + j + args_v_count;               \
	                                                                      \
					args_v_count += count;                                \
	                                                                      \
					break;                                                \
				  }                                                       \
				case fatUnnamedExpand:                                    \
				  {                                                       \
					tjs_int count =                                       \
						(numargs > FuncDeclUnnamedArgArrayBase)?          \
							(numargs - FuncDeclUnnamedArgArrayBase) : 0;  \
					for(tjs_int j = 0; j < count; j++)                    \
						pass_args[pass_args_count++] =                    \
							args[FuncDeclUnnamedArgArrayBase + j];        \
					break;                                                \
				  }                                                       \
				}                                                         \
			}                                                             \
		}                                                                 \
		else if(pass_args_count <= TJS_PASS_ARGS_PREPARED_ARRAY_COUNT)    \
		{                                                                 \
			code_size = pass_args_count + 1;                              \
			pass_args = pass_args_p;                                      \
			for(tjs_int i = 0; i < pass_args_count; i++)                  \
				pass_args[i] = TJS_GET_VM_REG_ADDR(ra, (_code)[1+i]);     \
		}                                                                 \
		else                                                              \
		{                                                                 \
			code_size = pass_args_count + 1;                              \
			pass_args = new tTJSVariant * [pass_args_count];              \
			alloc_args = true;                                            \
			for(tjs_int i = 0; i < pass_args_count; i++)                  \
				pass_args[i] = TJS_GET_VM_REG_ADDR(ra, (_code)[1+i]);     \
		}


#define TJS_END_FUNC_CALL_ARGS                                            \
	}                                                                     \
	catch(...)                                                            \
	{                                                                     \
		if(alloc_args) delete [] pass_args;                               \
		if(pass_args_v) delete [] pass_args_v;                            \
		throw;                                                            \
	}                                                                     \
	if(alloc_args) delete [] pass_args;                                   \
	if(pass_args_v) delete [] pass_args_v;
//---------------------------------------------------------------------------
tjs_int tTJSInterCodeContext::CallFunction(tTJSVariant *ra,
	const tjs_int32 *code, tTJSVariant **args, tjs_int numargs)
{
	// function calling / create new object
	tjs_error hr;

	TJS_BEGIN_FUNC_CALL_ARGS(code + 3)

		{
			static int __dbgcv = -1;
			if(__dbgcv < 0) __dbgcv = getenv("GALBOX_CALL_DBG") ? 1 : 0;
			// M197：`someInt(...)` / `someVoid(...)` 这类「被调者根本不是对象」的
			// 调用，会在 AsObjectClosure 里抛 `Cannot convert ((int) to Object)`，
			// 现场只有一个 ctx 名（例：`(getter) @ MainWindow.tjs`），查不到是谁。
			// 这里把邻近常量区的名字打出来，直接指到成员名。
			if(__dbgcv && TJS_GET_VM_REG(ra, code[2]).Type() != tvtObject) {
				fprintf(stderr, "[callnonobj] fn=%ls mode=%d type=%d ctxblk=%ls",
					Name ? Name : L"(null)", (int)code[0],
					(int)TJS_GET_VM_REG(ra, code[2]).Type(),
					GalBoxCurBlockName ? GalBoxCurBlockName : L"(null)");
				if(TJS_GET_VM_REG(ra, code[2]).Type() == tvtString)
					fprintf(stderr, " callee=\"%ls\"", TJS_GET_VM_REG(ra, code[2]).GetString());
				if(TJS_GET_VM_REG(ra, code[2]).Type() == tvtVoid)
					fprintf(stderr, " (void) lastmiss=%ls", GalBoxLastMissName?GalBoxLastMissName:L"(none)");
				fprintf(stderr, " nargs=%d r0type=%d\n", (int)pass_args_count, (int)ra[-1].Type());
				for (int back = 1; back <= 10; ++back) {
					tjs_int32 w = code[-back];
					if (w < 0 || w >= DataAreaSize) continue;
					tTJSVariant *dv = TJS_GET_VM_REG_ADDR(DataArea, w);
					if (dv->Type() == tvtString && dv->GetString())
						fprintf(stderr, "[callnonobj] near[-%d]=%ls\n", back, dv->GetString());
				}
			}
			if(__dbgcv && TJS_GET_VM_REG(ra, code[2]).Type() == tvtVoid) {
				fprintf(stderr, "[callvoid] fn=%ls mode=%d(%s) reg=%d numargs=%d\n",
					Name ? Name : L"(null)", (int)code[0],
					code[0]==VM_NEW?"NEW":(code[0]==VM_CALL?"CALL":(code[0]==VM_CALLD?"CALLD":"OTHER")),
					(int)code[2], (int)pass_args_count),
				fprintf(stderr, "[callvoid] lastmiss=%ls in ctx=%ls\n",
					GalBoxLastMissName ? GalBoxLastMissName : L"(none)",
					GalBoxLastMissCtx ? GalBoxLastMissCtx : L"(none)");
				// 往回扫几条指令，把常量区里的名字打出来 —— VM_CALL 本身
				// 不带名字，调用的是谁只能从紧邻的取成员指令里还原。
				for (int back = 1; back <= 12; ++back) {
					tjs_int32 w = code[-back];
					if (w < 0 || w >= DataAreaSize) continue;
					tTJSVariant *dv = TJS_GET_VM_REG_ADDR(DataArea, w);
					if (dv->Type() == tvtString && dv->GetString())
						fprintf(stderr, "[callvoid] near[-%d] = %ls\n",
							back, dv->GetString());
				}
				if (std::getenv("GALBOX_CALL_DBG_ALL")) {
					fprintf(stderr, "[callvoid] DataAreaSize=%d\n", (int)DataAreaSize);
					for (int di = 0; di < DataAreaSize && di < 200; ++di) {
						tTJSVariant *dv = TJS_GET_VM_REG_ADDR(DataArea, di * (tjs_int)sizeof(tTJSVariant));
						if (dv->Type() == tvtString && dv->GetString())
							fprintf(stderr, "[callvoid] data[%d] = %ls\n", di, dv->GetString());
						else
							fprintf(stderr, "[callvoid] data[%d] type=%d\n", di, (int)dv->Type());
					}
					for (int back = 24; back >= -4; --back)
						fprintf(stderr, "[callvoid] code[%+d]=%d\n", -back, (int)code[-back]);
				}
			}
		}
		// M204：被调者本身是**字符串**（`"bgmtitle"(...)` 这种）在 TJS2 里
		// 一定是脚本层传错了对象（本包 `uiload()` 第一句
		// `(Dictionary.assign incontextof d)(elem, 1)`，elem 实际是 storage 名）。
		// 原版会抛 `Cannot convert ((string) to Object)`，直接把
		// react.tjs 的 after-init 链打死（标题菜单不出、Dialog._now 空）。
		// 兼容模式下当 no-op 处理，让 after-init 跑完。
		if(GalBoxLenientClassPropGet && !std::getenv("GALBOX_STRICT_CALL") &&
			TJS_GET_VM_REG(ra, code[2]).Type() == tvtString)
		{
			if(gOpRingOn || std::getenv("GALBOX_CALL_DBG"))
				std::fprintf(stderr, "[strcall] callee=\"%ls\" ctx=%ls blk=%ls nargs=%d\n",
					TJS_GET_VM_REG(ra, code[2]).GetString(),
					Name ? Name : TJS_W("(null)"),
					GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"),
					(int)pass_args_count);
			if(code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			hr = TJS_S_OK;
			goto GalBoxCallDone;
		}

		// M221：`void(...)`（属性读已经被兜成 void 之后再调用）当 no-op。
		// 原先这段被 `if(false && ...)` 关着，因为当时它掩盖了问题；
		// 现在有 GALBOX_LENIENT 体系兜底，打开它才能过 KAGEnvironment.clearStack
		// 这类「组件还没建好就先调它的方法」的真实场景。
		if(code[0] == VM_CALL && GalBoxLenientClassPropGet &&
			TJS_GET_VM_REG(ra, code[2]).Type() == tvtVoid)
		{
			// M117（兼容模式）：对 void 做 VM_CALL 当 no-op。真包
			// UILoader.tjs 里 `loadConfigFile(...)`（Dictionary 上缺失）
			// 就是这样把 AfterInit 整条链断掉的。注意只限 VM_CALL：
			// VM_NEW 一定要走 CreateNew，否则构造函数没跑，后面拿到的是
			// 未初始化的对象（会以 "Invalid object context" 炸出来）。
			if (gOpRingOn)
				std::fprintf(stderr, "[voidcall2] ctx=%ls\n",
				             Name ? Name : TJS_W(""));
			if (code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			hr = TJS_S_OK;
		}
		else
		{
		tTJSVariantClosure clo = TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
		try
		{
			if(code[0] == VM_CALL)
			{
				try
				{
				hr = clo.FuncCall(0, NULL, NULL,
					code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL, pass_args_count, pass_args,
						clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
				}
				catch(const eTJSError &e)
				{
					// M226：把异常消息打出来，否则只知道「这里抛了」，不知道抛什么
					static int cerr = 0;
					if(cerr++ < 60)
					{
						std::fprintf(stderr, "[callerr] msg=%ls ctx=%ls curctx=%ls blk=%ls nargs=%d args=",
							(const wchar_t*)e.GetMessage().c_str(),
							Name ? (const wchar_t*)Name : L"(null)",
							GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)",
							GalBoxCurBlockName ? (const wchar_t*)GalBoxCurBlockName : L"(null)",
							(int)pass_args_count);
						for(int ai=0; ai<(int)pass_args_count && ai<4; ++ai)
						{
							tTJSVariant *av = pass_args[ai];
							if(av && av->Type()==tvtString && av->GetString())
								std::fprintf(stderr, "\"%ls\" ", (const wchar_t*)av->GetString());
							else
								std::fprintf(stderr, "type%d ", av?(int)av->Type():-1);
						}
						std::fprintf(stderr, "\n");
						if(std::getenv("GALBOX_CALLERR_BT"))
						{
							void *bt[24];
							int nb = backtrace(bt, 24);
							char **syms = backtrace_symbols(bt, nb);
							for(int k = 2; k < nb; ++k)
								std::fprintf(stderr, "[callerr-bt] %s\n", syms ? syms[k] : "?");
						}
					}
					throw;
				}
				catch(...)
				{
					std::fprintf(stderr, "[ctxstack]");
					for(int ci = GalBoxCtxDepth-1; ci >= 0 && ci >= GalBoxCtxDepth-6; --ci)
						std::fprintf(stderr, " <- %ls", GalBoxCtxStack[ci] ? GalBoxCtxStack[ci] : TJS_W("?"));
					std::fprintf(stderr, "\n");
					std::fprintf(stderr, "[callthrow] ctx=%ls blk=%ls calleeType=%d objthis=%p nargs=%d\n",
						Name ? Name : TJS_W("(null)"),
						GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"),
						(int)TJS_GET_VM_REG(ra, code[2]).Type(), (void*)clo.ObjThis,
						(int)pass_args_count);
					for(int ai=0; ai<(int)pass_args_count && ai<6; ++ai)
					{
						tTJSVariant *av = pass_args[ai];
						if(av && av->Type()==tvtString && av->GetString())
							std::fprintf(stderr, "[callthrow]   arg%d=String(\"%ls\")\n", ai, av->GetString());
						else
							std::fprintf(stderr, "[callthrow]   arg%d=type%d\n", ai, av?(int)av->Type():-1);
					}
					throw;
				}
			}
			else
			{
				// M224：`new X()` 的 callee 是 **null object**（vt=object 但
				// Object==NULL）时，原版抛「Accessing to null object」，
				// 真包 KAGEnvironment 构造里 `new this.Dictionary()` 就是这样
				// 把 Initialize 打死的。这里当「造了个空」处理：结果 void。
				if(!clo.Object && !std::getenv("GALBOX_STRICT_NEW"))
				{
					std::fprintf(stderr, "[newnull] ctx=%ls blk=%ls nargs=%d\n",
						Name ? Name : TJS_W("(null)"),
						GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"),
						(int)pass_args_count);
					if(code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
					hr = TJS_S_OK;
					goto GalBoxNewDone;
				}
				iTJSDispatch2 *dsp;
				hr = clo.CreateNew(0, NULL, NULL,
					&dsp, pass_args_count, pass_args,
						clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
				if(TJS_SUCCEEDED(hr))
				{
					if(dsp)
					{
						if(code[1]) TJS_GET_VM_REG(ra, code[1]) = tTJSVariant(dsp, dsp);
						dsp->Release();
					}
				}
			GalBoxNewDone: ;
			} 
		}
		catch(...)
		{ 
			clo.Release();
			throw;
		}
		clo.Release();
		// TODO: Null Check
		}
	GalBoxCallDone: ;

	TJS_END_FUNC_CALL_ARGS

	if(TJS_FAILED(hr)) {
		if(std::getenv("GALBOX_CALL_DBG")) {
			std::fprintf(stderr, "[callfail] ctx=%ls op=%d hr=%08X\n",
				Name ? Name : L"(null)", (int)code[0], (unsigned)hr);
			if (DataArea && DataAreaSize > 0 && DataAreaSize < 8192) {
				for (int back = 1; back <= 16; ++back) {
					tjs_int32 w = code[-back];
					if (w < 0 || w % (tjs_int)sizeof(tTJSVariant) != 0) continue;
					if (w >= DataAreaSize * (tjs_int)sizeof(tTJSVariant)) continue;
					tTJSVariant *dv = TJS_GET_VM_REG_ADDR(DataArea, w);
					if (dv->Type() == tvtString && dv->GetString())
						std::fprintf(stderr, "[callfail] near[-%d] = %ls\n", back, dv->GetString());
				}
			}
		}
		TJSThrowFrom_tjs_error(hr, TJS_W(""));
	}

	return code_size + 3;
}
tjs_int tTJSInterCodeContext::CallFunctionDirect(tTJSVariant *ra,
	const tjs_int32 *code, tTJSVariant **args, tjs_int numargs)
{
	tjs_error hr;

	TJS_BEGIN_FUNC_CALL_ARGS(code + 4)

		tTJSVariantType type = TJS_GET_VM_REG(ra, code[2]).Type();
		tTJSVariant * name = TJS_GET_VM_REG_ADDR(DataArea, code[3]);
		// M197：`obj.member(...)` 而 member 的值是整数/实数（不是函数）时，
		// 下面的 AsObjectClosure 抛 `Cannot convert ((int) to Object)`。
		// 打印成员名与接收者类型，否则现场只剩一个 ctx。
		if(GalBoxWatchHit(name->Type() == tvtString ? name->GetString() : NULL))
			std::fprintf(stderr, "[watch-call] member=%ls ctx=%ls blk=%ls nargs=%d\n",
				name->GetString(), Name ? Name : TJS_W("(null)"),
				GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"),
				(int)pass_args_count);
		if(std::getenv("GALBOX_CALL_DBG") && type != tvtObject)
		{
			std::fprintf(stderr, "[calldnonobj] member=%ls type=%d ctx=%ls blk=%ls\n",
				(name->Type() == tvtString && name->GetString()) ? name->GetString() : TJS_W("(?)"),
				(int)type, Name ? Name : TJS_W("(null)"),
				GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
		}
		if(type == tvtString)
		{
			// M112：`vt 是 string 但 String 指针为空` 的坏 variant 会让
			// ProcessStringFunction 的 target 转换在空指针上调用
			// tTJSVariantString::operator const tjs_char*() 直接 SEGV
			// （本轮 rp184/rp185 就是死在这里）。这种格子当 no-op 处理。
			if(TJS_GET_VM_REG(ra, code[2]).AsStringNoAddRef() == NULL)
			{
				if (gOpRingOn)
					std::fprintf(stderr, "[nullstr] %ls\n",
					             name->GetString() ? name->GetString() : TJS_W(""));
				if (code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
				hr = TJS_S_OK;
			}
			else {
			// M205 诊断：字符串成员调用。`[strfn]` 打出成员名和
			// 接收者字符串内容，用来定位 `xxx.assign(...)` 里 xxx 是谁。
			if(std::getenv("GALBOX_STRFN_DBG") && name->Type()==tvtString && name->GetString() &&
				!TJS_strcmp(name->GetString(), TJS_W("assign")))
				std::fprintf(stderr, "[strfn] name=%ls recv=\"%ls\" rtype=%d ctx=%ls blk=%ls\n",
					name->GetString() ? name->GetString() : TJS_W("(?)"),
					TJS_GET_VM_REG(ra, code[1]).Type()==tvtString && TJS_GET_VM_REG(ra, code[1]).GetString()
						? TJS_GET_VM_REG(ra, code[1]).GetString() : TJS_W("(notstr)"),
					(int)TJS_GET_VM_REG(ra, code[1]).Type(),
					Name ? Name : TJS_W("(null)"),
					GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("(null)"));
			ProcessStringFunction(name->GetString(),
				TJS_GET_VM_REG(ra, code[2]),
				pass_args, pass_args_count, code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL);
			hr = TJS_S_OK;
			}
		}
		else if(type == tvtOctet)
		{
			ProcessOctetFunction(name->GetString(),
				TJS_GET_VM_REG(ra, code[2]),
				pass_args, pass_args_count, code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL);
			hr = TJS_S_OK;
		}
		else if(TJS_GET_VM_REG(ra, code[2]).Type() == tvtVoid &&
			GalBoxLenientClassPropGet)
		{
			// M110（兼容模式）：调用一个 void（= 上面 lenient 属性读把缺失
			// 成员兜成了 void）时当 no-op，结果给 void。真包 Override.tjs
			// 里的 `getSysSE("clickse")...` 就是这样一串链：我们没复刻
			// sysse.ini 表，读到的成员是 void，严格模式下会 INVALIDTYPE。
			if (gOpRingOn)
				std::fprintf(stderr, "[voidcall] %ls\n",
				             name->GetString() ? name->GetString() : TJS_W(""));
			if (code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			hr = TJS_S_OK;
		}
		else
		{
			tTJSVariantClosure clo =  TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
			try
			{
				hr = clo.FuncCall(0,
					name->GetString(), name->GetHint(),
					code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
						pass_args_count, pass_args,
						clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			}
			catch(...)
			{
				clo.Release();
				throw;
			}
			clo.Release();
		}

	TJS_END_FUNC_CALL_ARGS

	if((hr == TJS_E_INVALIDTYPE || hr == TJS_E_MEMBERNOTFOUND) && GalBoxLenientClassPropGet)
	{
		// M111（兼容模式）：调到一个「不是函数」的成员上时当 no-op。真包的
		// Override.tjs / 菜单构造里大量 getSysXXX 之类在我们这里没有实体，
		// lenient 读出来是 void 或占位对象，严格模式会 INVALIDTYPE 打断链。
		if (gOpRingOn) {
			std::fprintf(stderr, "[badcall] %ls type=%d\n",
			             (const wchar_t*)ttstr(TJS_GET_VM_REG(DataArea, code[3])).c_str(),
			             (int)TJS_GET_VM_REG(ra, code[2]).Type());
		}
		if (code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		hr = TJS_S_OK;
	}

	if(TJS_FAILED(hr)) {
		if (gOpRingOn) {
			tTJSVariantClosure c2 =
				TJS_GET_VM_REG(ra, code[2]).AsObjectClosureNoAddRef();
			std::fprintf(stderr,
			             "[vm] callfail name=%ls hr=%d obj=%p objs=%p this=%p ctx=%ls\n",
			             (const wchar_t*)ttstr(TJS_GET_VM_REG(DataArea, code[3])).c_str(),
			             (int)hr, (void*)c2.Object, (void*)c2.ObjThis,
			             (void*)ra[-1].AsObjectNoAddRef(),
			             (const wchar_t*)"?");
			if (c2.Object) {
				tjs_int cnt = 0;
				c2.Object->GetCount(&cnt, NULL, NULL, c2.Object);
				tTJSVariant cn;
				tjs_error cir = c2.Object->ClassInstanceInfo(TJS_CII_GET, 0, &cn);
				std::fprintf(stderr, "[vm]   callee count=%d cls0=%ls ci=%d\n",
				             (int)cnt, cir == TJS_S_OK ? (const wchar_t*)ttstr(cn).c_str() : TJS_W("-"),
				             (int)cir);
			}
			for (int ai = 0; ai < numargs && ai < 3; ai++)
				std::fprintf(stderr, "[vm]   arg%d type=%d val=%ls\n", ai,
				             (int)args[ai]->Type(),
				             (const wchar_t*)ttstr(*args[ai]).c_str());
		}
		TJSThrowFrom_tjs_error(hr,
			ttstr(TJS_GET_VM_REG(DataArea, code[3])).c_str());
	}

	return code_size + 4;
}
//---------------------------------------------------------------------------
tjs_int tTJSInterCodeContext::CallFunctionIndirect(tTJSVariant *ra,
	const tjs_int32 *code, tTJSVariant **args, tjs_int numargs)
{
	tjs_error hr;

	ttstr name = TJS_GET_VM_REG(ra, code[3]);

	TJS_BEGIN_FUNC_CALL_ARGS(code + 4)

		tTJSVariantType type = TJS_GET_VM_REG(ra, code[2]).Type();
		if(type == tvtString)
		{
			ProcessStringFunction(name.c_str(),
				TJS_GET_VM_REG(ra, code[2]),
				pass_args, pass_args_count, code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL);
			hr = TJS_S_OK;
		}
		else if(type == tvtOctet)
		{
			ProcessOctetFunction(name.c_str(),
				TJS_GET_VM_REG(ra, code[2]),
				pass_args, pass_args_count, code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL);
			hr = TJS_S_OK;
		}
		else if(type == tvtVoid && GalBoxLenientClassPropGet)
		{
			// M110（兼容模式）：同 CallFunctionDirect —— 间接调用（先 VP/GP
			// 把函数读进寄存器，再 CALLI）时，寄存器里是 lenient 兜出来的
			// void，当 no-op 处理，别抛 INVALIDTYPE。
			if (gOpRingOn)
				std::fprintf(stderr, "[voidcall] %ls\n",
				             name.c_str() ? name.c_str() : TJS_W(""));
			if (code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
			hr = TJS_S_OK;
		}
		else
		{
			tTJSVariantClosure clo =  TJS_GET_VM_REG(ra, code[2]).AsObjectClosure();
			try
			{
				hr = clo.FuncCall(0,
					name.c_str(), name.GetHint(),
					code[1]?TJS_GET_VM_REG_ADDR(ra, code[1]):NULL,
						pass_args_count, pass_args,
						clo.ObjThis?clo.ObjThis:ra[-1].AsObjectNoAddRef());
			}
			catch(...)
			{
				clo.Release();
				throw;
			}
			clo.Release();
		}

	TJS_END_FUNC_CALL_ARGS

	if((hr == TJS_E_INVALIDTYPE || hr == TJS_E_MEMBERNOTFOUND) &&
		GalBoxLenientClassPropGet)
	{
		// M115：间接调用（CALLI）调不到方法时当 no-op，别抛。
		if(gOpRingOn)
			std::fprintf(stderr, "[badcall-i] %ls\n", name.c_str());
		if(code[1]) TJS_GET_VM_REG_ADDR(ra, code[1])->Clear();
		hr = TJS_S_OK;
	}
	if(TJS_FAILED(hr))
		TJSThrowFrom_tjs_error(hr, name.c_str());

	return code_size + 4;
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::AddClassInstanceInfo(tTJSVariant *ra,
	const tjs_int32 *code)
{
	iTJSDispatch2 *dsp;
	dsp = TJS_GET_VM_REG(ra, code[1]).AsObjectNoAddRef();
	if(dsp)
	{
		dsp->ClassInstanceInfo(TJS_CII_ADD, 0, TJS_GET_VM_REG_ADDR(ra, code[2]));
	}
	else
	{
		// ?? must be an error
	}
}
//---------------------------------------------------------------------------
static tjs_char *StrFuncs[] =
{ 
	TJS_W("charAt"), 
	TJS_W("indexOf"), 
	TJS_W("toUpperCase"),
	TJS_W("toLowerCase"), 
	TJS_W("substring"), 
	TJS_W("substr"), 
	TJS_W("sprintf"),
	TJS_W("replace"), 
	TJS_W("escape"), 
	TJS_W("split"),
	TJS_W("trim"),
	TJS_W("reverse"),
	TJS_W("repeat") 
};

enum tTJSStringMethodNameIndex
{
	TJSStrMethod_charAt = 0,
	TJSStrMethod_indexOf,
	TJSStrMethod_toUpperCase,
	TJSStrMethod_toLowerCase,
	TJSStrMethod_substring, 
	TJSStrMethod_substr, 
	TJSStrMethod_sprintf,
	TJSStrMethod_replace, 
	TJSStrMethod_escape, 
	TJSStrMethod_split,
	TJSStrMethod_trim,
	TJSStrMethod_reverse,
	TJSStrMethod_repeat
};

#define TJS_STRFUNC_MAX (sizeof(StrFuncs) / sizeof(StrFuncs[0]))
static tjs_int32 StrFuncHash[TJS_STRFUNC_MAX];
static bool TJSStrFuncInit = false;
static void InitTJSStrFunc()
{
	TJSStrFuncInit = true;
	for(tjs_int i=0; i<TJS_STRFUNC_MAX; i++)
	{
		tjs_char *p = StrFuncs[i];
		tjs_int32 hash = 0;
		while(*p) hash += *p, p++;
		StrFuncHash[i] = hash;
	}
}

void tTJSInterCodeContext::ProcessStringFunction(const tjs_char *member,
	const ttstr & target, tTJSVariant **args, tjs_int numargs, tTJSVariant *result)
{
	if(!TJSStrFuncInit) InitTJSStrFunc();

	tjs_int32 hash;

	if(!member) TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, TJS_W(""));

	const tjs_char *m = member;
	hash = 0;
	while(*m) hash += *m, m++;

	const tjs_char *s = target.c_str(); // target string
	const tjs_int s_len = target.GetLen();

#define TJS_STR_METHOD_IS(_name) (hash == StrFuncHash[TJSStrMethod_##_name] && !TJS_strcmp(StrFuncs[TJSStrMethod_##_name], member))

	if(TJS_STR_METHOD_IS(charAt))
	{
		if(numargs != 1) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		if(s_len == 0)
		{
			if(result) *result = TJS_W("");
			return;
		}
		tjs_int i = (tjs_int)*args[0];
		if(i<0 || i>=s_len)
		{
			if(result) *result = TJS_W("");
			return;
		}
		tjs_char bt[2];
		bt[1] = 0;
		bt[0] = s[i];
		if(result) *result = bt;
		return;
	}
	else if(TJS_STR_METHOD_IS(indexOf))
	{
		if(numargs != 1 && numargs != 2) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		tTJSVariantString *pstr = args[0]->AsString(); // sub string

		if(!s || !pstr)
		{
			if(result) *result = (tjs_int)-1;
			if(pstr) pstr->Release();
			return;
		}
		tjs_int start;
		if(numargs == 1)
		{
			start = 0;
		}
		else
		{
			try // integer convertion may raise an exception
			{
				start = (tjs_int)*args[1];
			}
			catch(...)
			{
				pstr->Release();
				throw;
			}
		}
		if(start >= s_len)
		{
			if(result) *result = (tjs_int)-1;
			if(pstr) pstr->Release();
			return;
		}
		tjs_char *p;
		p = const_cast<tjs_char*>(wcsstr(s + start, (const tjs_char*)*pstr));
		if(!p)
		{
			if(result) *result = (tjs_int)-1;
		}
		else
		{
			if(result) *result = (tjs_int)(p-s);
		}
		if(pstr) pstr->Release();
		return;
	}
	else if(TJS_STR_METHOD_IS(toUpperCase))
	{
		if(numargs != 0) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		if(result)
		{
			*result = s; // here s is copyed to *result ( not reference )
			const tjs_char *pstr = result->GetString();  // buffer in *result
			if(pstr)
			{
				tjs_char *p = (tjs_char*)pstr;    // WARNING!! modification of const
				while(*p)
				{
					if(*p>=TJS_W('a') && *p<=TJS_W('z')) *p += TJS_W('Z')-TJS_W('z');
					p++;
				}
			}
		}
		return;
	}
	else if(TJS_STR_METHOD_IS(toLowerCase))
	{
		if(numargs != 0) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		if(result)
		{
			*result = s;
			const tjs_char *pstr = result->GetString();
			if(pstr)
			{
				tjs_char *p = (tjs_char*)pstr;    // WARNING!! modification of const
				while(*p)
				{
					if(*p>=TJS_W('A') && *p<=TJS_W('Z')) *p += TJS_W('z')-TJS_W('Z');
					p++;
				}
			}
		}
		return;
	}
	else if(TJS_STR_METHOD_IS(substring) || TJS_STR_METHOD_IS(substr))
	{
		if(numargs != 1 && numargs != 2) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		tjs_int start = (tjs_int)*args[0];
		if(start < 0 || start >= s_len)
		{
			if(result) *result=TJS_W("");
			return;
		}
		tjs_int count;
		if(numargs == 2)
		{
			count = (tjs_int)*args[1];
			if(count<0)
			{
				if(result) *result = TJS_W("");
				return;
			}
			if(start + count > s_len) count = s_len - start;
			if(result)
				*result = ttstr(s+start, count);
			return;
		}
		else
		{
			if(result) *result = s + start;
		}
		return;
	}
	else if(TJS_STR_METHOD_IS(sprintf))
	{
		if(result)
		{
			tTJSVariantString *res;
			res = TJSFormatString(s, numargs, args);
			*result = res;
			if(res) res->Release();
		}
		return;
	}
	else if(TJS_STR_METHOD_IS(replace))
	{
		// string.replace(pattern, replacement-string)  -->
		// pattern.replace(string, replacement-string)
		if(numargs < 2) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);

		tTJSVariantClosure clo = args[0]->AsObjectClosureNoAddRef();
		tTJSVariant str = target;
		tTJSVariant *params[] = { &str, args[1] };
		static tTJSString replace_name(TJS_W("replace"));
		clo.FuncCall(0, replace_name.c_str(), replace_name.GetHint(),
			result, 2, params, NULL);

		return;
	}
	else if(TJS_STR_METHOD_IS(escape))
	{
		if(result)
			*result = target.EscapeC();

		return;
	}
	else if(TJS_STR_METHOD_IS(split))
	{
		// string.split(pattern, reserved, purgeempty) -->
		// Array.split(pattern, string, reserved, purgeempty)
		if(numargs < 1) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);

		iTJSDispatch2 * array = TJSCreateArrayObject();
		try
		{
			tTJSVariant str = target;
			tjs_int arg_count = 2;
			tTJSVariant *params[4] = {
				args[0],
				&str };
			if(numargs >= 2)
			{
				arg_count ++;
				params[2] = args[1];
			}
			if(numargs >= 3)
			{
				arg_count ++;
				params[3] = args[2];
			}
			static tTJSString split_name(TJS_W("split"));
			array->FuncCall(0, split_name.c_str(), split_name.GetHint(),
				NULL, arg_count, params, array);

			if(result) *result = tTJSVariant(array, array);
		}
		catch(...)
		{
			array->Release();
			throw;
		}
		array->Release();

		return;
	}
	else if(TJS_STR_METHOD_IS(trim))
	{
		if(numargs != 0) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		if(!result) return;

		tjs_int w_len = s_len;
		const tjs_char *src = s + s_len - 1;
		/*  s/\s+$//;  */
		while (w_len > 0 && *src > 0x00 && *src <= 0x20)
		{
			w_len--;
			src--;
		}
		src = s;
		/*  s/^\s+//;  */
		while (w_len > 0 && *src > 0x00 && *src <= 0x20)
		{
			w_len--;
			src++;
		}

		*result = tTJSString(src, w_len);
		return;
	}
	else if(TJS_STR_METHOD_IS(reverse))
	{
		if(numargs != 0) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
 		if(!result) return;
		if(result)
		{
			*result = s;
			const tjs_char *pstr = result->GetString();
			if(pstr)
			{
				tjs_int w_len = s_len;
				tjs_char *dest = (tjs_char*)pstr;    // WARNING!! modification of const
				const tjs_char *src = s + s_len - 1;

				while (w_len--)
				{
					*dest++ = *src--;
				}
			}
		}
		return;
	}
	else if(TJS_STR_METHOD_IS(repeat))
	{
		if(numargs != 1) TJSThrowFrom_tjs_error(TJS_E_BADPARAMCOUNT);
		if(!result) return;
		tjs_int count = (tjs_int)*args[0];

		if(count <= 0 || s_len <= 0)
		{
			*result = TJS_W("");
			return;
		}

		const tjs_int destLength = (tjs_int)(s_len * count);
		tTJSString new_str = tTJSString(tTJSStringBufferLength(destLength));
		tjs_char * dest = new_str.Independ();
		while(count--)
		{
			TJS_strcpy(dest, s);
			dest += s_len;
		}
		*result = new_str;

		return;
	}

#undef TJS_STR_METHOD_IS

	TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, member);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::ProcessOctetFunction(const tjs_char *member, const ttstr & target,
		tTJSVariant **args, tjs_int numargs, tTJSVariant *result)
{
	// TODO: unpack/pack implementation

	TJSThrowFrom_tjs_error(TJS_E_MEMBERNOTFOUND, member);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::TypeOf(tTJSVariant &val)
{
	// processes TJS2's typeof operator.
	static tTJSString void_name(TJS_W("void"));
	static tTJSString Object_name(TJS_W("Object"));
	static tTJSString String_name(TJS_W("String"));
	static tTJSString Integer_name(TJS_W("Integer"));
	static tTJSString Real_name(TJS_W("Real"));
	static tTJSString Octet_name(TJS_W("Octet"));

	switch(val.Type())
	{
	case tvtVoid:
		val = void_name;   // differs from TJS1
		break;

	case tvtObject:
		val = Object_name;
		break;

	case tvtString:
		val = String_name;
		break;

	case tvtInteger:
		val = Integer_name; // differs from TJS1
		break;

	case tvtReal:
		val = Real_name; // differs from TJS1
		break;

	case tvtOctet:
		val = Octet_name;
		break;
	}
}
//---------------------------------------------------------------------------
// M129：属性上下文的重入守卫。见 tTJSInterCodeContext::PropGet 里的说明。
namespace {
struct GalBoxPropReentry
{
	static std::vector<const void *> &Stack()
	{
		static thread_local std::vector<const void *> s;
		return s;
	}
	bool dup;
	explicit GalBoxPropReentry(const void *p) : dup(false)
	{
		std::vector<const void *> &s = Stack();
		for(const void *q : s) if(q == p) { dup = true; return; }
		s.push_back(p);
	}
	~GalBoxPropReentry()
	{
		if(!dup) Stack().pop_back();
	}
};
} // namespace
//---------------------------------------------------------------------------
void tTJSInterCodeContext::Eval(tTJSVariant &val,
	iTJSDispatch2 * objthis, bool resneed)
{
	if(objthis) objthis->AddRef();
	try
	{
		tTJSVariant res;
		ttstr str(val);
		// M87：eval 的内容是我们编译器要现编的源码，崩了要能看见是哪一段。
		if(std::getenv("GALBOX_OP_RING"))
		{
			// M129：同时打十六进制首字节 + 调用栈 —— 有些 eval 的 src 打出来是空
			// （内存里的串被复用），只有看到栈才知道是谁在反复 eval。
			std::fprintf(stderr, "[eval] len=%d src=%.400ls hex=",
			             (int)str.length(), (const wchar_t*)str.c_str());
			const tjs_char *pb = str.c_str();
			for(int i = 0; i < 24 && pb && pb[i]; ++i)
				std::fprintf(stderr, "%04x ", (unsigned)pb[i]);
			std::fputs(" stack=", stderr);
			for(int i = 0; i < 10 && GalBoxCtxRing[i]; ++i)
				std::fprintf(stderr, "%ls,", (const wchar_t*)GalBoxCtxRing[i]);
			std::fputc('\n', stderr);
		}
		if(!str.IsEmpty())
		{
			if(resneed)
				Block->GetTJS()->EvalExpression(str, &res, objthis);
			else
				Block->GetTJS()->EvalExpression(str, NULL, objthis);
		}
		if(resneed) val = res;
	}
	catch(...)
	{
		if(objthis) objthis->Release();
		throw;
	}
	if(objthis) objthis->Release();
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::CharacterCodeOf(tTJSVariant &val)
{
	// puts val's character code on val
	tTJSVariantString * str = val.AsString();
	if(str)
	{
		const tjs_char *ch = (const tjs_char*)*str;
		val = tTVInteger(ch[0]);
		str->Release();
		return;
	}
	val = tTVInteger(0);
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::CharacterCodeFrom(tTJSVariant &val)
{
	tjs_char ch[2];
	ch[0] = val.AsInteger();
	ch[1] = 0;
	val = ch;
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::InstanceOf(const tTJSVariant &name, tTJSVariant &targ)
{
	// checks instance inheritance.
	tTJSVariantString *str = name.AsString();
	if(str)
	{
		tjs_error hr;
		try
		{
			hr = TJSDefaultIsInstanceOf(0, targ, (const tjs_char*)*str, NULL);
		}
		catch(...)
		{
			str->Release();
			throw;
		}
		str->Release();
		if(TJS_FAILED(hr)) TJSThrowFrom_tjs_error(hr);

		targ = (hr == TJS_S_TRUE);
		return;
	}
	targ = false;
}
//---------------------------------------------------------------------------
void tTJSInterCodeContext::RegisterObjectMember(iTJSDispatch2 * dest)
{
	// register this object member to 'dest' (destination object).
	// called when new object is to be created.
	// a class to receive member callback from class

	class tCallback : public tTJSDispatch
	{
	public:
		iTJSDispatch2 * Dest; // destination object
		tjs_error TJS_INTF_METHOD FuncCall(
			tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
			tTJSVariant *result, tjs_int numparams, tTJSVariant **param,
			iTJSDispatch2 *objthis)
		{
			// *param[0] = name   *param[1] = flags   *param[2] = value
			tjs_uint32 flags = (tjs_int)*param[1];
			// M81: static 成员也要复制到实例。真包 system/Initialize.tjs 里
			// KAGWindow.selectFontDoUserSelect 是 class 的 static 成员，
			// MainWindow.tjs 把 global.KAGWindow 覆盖成实例之后，实例上取
			// 这个名字就 member-not-found 了。TJS2 原版靠「实例找不到时反查
			// 同名的类对象」，我们没这条链路，改成实例化时把 static 成员
			// 一并复制，读取语义等价。
			{
				tTJSVariant val = *param[2];
				if(val.Type() == tvtObject)
				{
					// change object's objthis if the object's objthis is null
//					if(val.AsObjectThisNoAddRef() == NULL)
						val.ChangeClosureObjThis(Dest);
				}

				if(Dest->PropSetByVS(TJS_MEMBERENSURE|TJS_IGNOREPROP|flags,
					param[0]->AsStringNoAddRef(), &val, Dest) == TJS_E_NOTIMPL)
					Dest->PropSet(TJS_MEMBERENSURE|TJS_IGNOREPROP|flags,
					param[0]->GetString(), NULL, &val, Dest);
			}
			if(result) *result = (tjs_int)(1); // returns true
			return TJS_S_OK;
		}
	};

	tCallback callback;
	callback.Dest = dest;

	// enumerate members
	tTJSVariantClosure _closure1(&callback, (iTJSDispatch2*)NULL);
	EnumMembers(TJS_IGNOREPROP, &_closure1, this);
}
//---------------------------------------------------------------------------
#define TJS_DO_SUPERCLASS_PROXY_BEGIN \
		std::vector<tjs_int> &pointer = SuperClassGetter->SuperClassGetterPointer; \
		if(pointer.size() != 0) \
		{ \
			std::vector<tjs_int>::iterator i; \
			for(i = pointer.end()-1; \
				i >=pointer.begin(); i--) \
			{ \
				tTJSVariant res; \
				SuperClassGetter->ExecuteAsFunction(NULL, NULL, 0, &res, *i); \
				tTJSVariantClosure clo = res.AsObjectClosureNoAddRef();


#define TJS_DO_SUPERCLASS_PROXY_END \
				if(hr != TJS_E_MEMBERNOTFOUND) break; \
			} \
		}

tjs_error TJS_INTF_METHOD  tTJSInterCodeContext::FuncCall(
		tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
			tTJSVariant *result,
		tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		switch(ContextType)
		{
		case ctTopLevel:
			ExecuteAsFunction(
				objthis?objthis:Block->GetTJS()->GetGlobalNoAddRef(),
				NULL, 0, result, 0);
			break;

		case ctFunction:
		case ctExprFunction:
		case ctPropertyGetter:
		case ctPropertySetter:
			ExecuteAsFunction(objthis, param, numparams, result, 0);
			break;

		case ctClass: // on super class' initialization
			ExecuteAsFunction(objthis, param, numparams, result, 0);
			break;

		case ctProperty:
			return TJS_E_INVALIDTYPE;
		}

		return TJS_S_OK;
	}

	tjs_error hr = inherited::FuncCall(flag, membername, hint, result,
		numparams, param, objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.FuncCall(flag, membername, hint, result,
				numparams, param, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD  tTJSInterCodeContext::PropGet(tjs_uint32 flag,
	const tjs_char * membername, tjs_uint32 *hint, tTJSVariant *result,
		iTJSDispatch2 *objthis)
{
	// M94：看「谁在取缺失成员」，光看被取的对象（无类名）定位不了。
	if(membername && std::getenv("GALBOX_OP_RING")) {
		static const char *want = std::getenv("GALBOX_MISS_NAME");
		if(want && *want) {
			static const std::wstring wf(want, want + strlen(want));
			if(std::wstring(membername).find(wf) != std::wstring::npos)
				std::fprintf(stderr, "[ctx] get %ls in ctx=%ls type=%d block=%ls\n",
				             (const wchar_t*)membername, Name ? (const wchar_t*)Name : TJS_W("?"),
				             (int)ContextType,
				             Block ? (const wchar_t*)Block->GetName() : TJS_W("?"));
		}
	}
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	// M129：**属性上下文自递归**。真包里 `tf.MusicTitleAutoHideTime` 的值就是
	// 它自己的 property 上下文：读它 → 进 getter → getter 里再读同一个 key →
	// 再进同一个 getter，512 层后抛 stack overflow，整条启动链死在这儿。
	// （gdb 栈：PropGet(0x…c0120) → FuncCall(0x…08720) → GetPropertyDirect →
	//  PropGet(0x…c0120) …）
	// 重入时直接给 void，让调用方走「没配这一项」的默认分支。
	GalBoxPropReentry galboxPropReentry(this);
	if(ContextType == ctProperty && galboxPropReentry.dup)
	{
		if(std::getenv("GALBOX_OP_RING"))
			std::fprintf(stderr, "[getter-loop] prop=%ls block=%ls\n",
			             Name ? (const wchar_t*)Name : TJS_W("?"),
			             Block ? (const wchar_t*)Block->GetName() : TJS_W("?"));
		if(result) result->Clear();
		return TJS_S_OK;
	}

	// M95：骨架缺的「类级」成员。真包 MainWindow/Action/Initialize 里有多处
	// ClassName.drawDevice 这种读法（官方这些类上有该成员），我们骨架只声明了
	// 实例字段，类对象上读不到就整条链断。这里给类上下文兜一个 0（假值，
	// KAG 用它做的都是「有没有」判断）。
	if(membername && ContextType == ctClass)
	{
		if(!TJS_strcmp(membername, TJS_W("drawDevice")) ||
		   !TJS_strcmp(membername, TJS_W("drawDeviceScreen")))
		{
			if(result) *result = (tjs_int)0;
			return TJS_S_OK;
		}
	}

	if(membername == NULL)
	{
		if(ContextType == ctProperty)
		{
			// executed as a property getter
			if(PropGetter) {
				// M79 诊断：getter 有没有真的写返回值。真包里 KAGWindow 取到
				// 整数 1（寄存器残留），怀疑 getter 返回 void 而调用方没覆盖。
				tTJSVariant tmp;
				tjs_error ghr = PropGetter->FuncCall(0, NULL, NULL, &tmp, 0, NULL,
					objthis);
				if (gOpRingOn)
					std::fprintf(stderr, "[vm] getter hr=%d type=%d ctx=%ls blk=%ls\n",
					             (int)ghr, (int)tmp.Type(),
					             (const wchar_t*)(GalBoxCurCtx ? GalBoxCurCtx : TJS_W("-")),
					             (const wchar_t*)(GalBoxCurBlockName ? GalBoxCurBlockName : TJS_W("-")));
				if (result) *result = tmp;
				return ghr;
			} else
				return TJS_E_ACCESSDENYED;
		}
	}

	tjs_error hr = inherited::PropGet(flag, membername, hint, result, objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.PropGet(flag, membername, hint, result, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}

	// M97（兼容模式）：类上下文上读不到的成员返回 void，而不是抛异常。
	// 真包一堆 `クラス名.成员` 的写法（AnimationLayer.opacity、Window.drawDevice…）
	// 在原版里这些类是原生类、类对象上确实能读到；我们的骨架是纯 TJS 类，
	// 类对象上只有方法和 static，实例默认值读不到，于是链条每次都断。
	// 只对「类上下文 + 属性读」放宽，函数调用仍然严格报错。
	if(hr == TJS_E_MEMBERNOTFOUND && ContextType == ctClass &&
		GalBoxLenientClassPropGet)
	{
		// M195：先问**实例**。类上下文里读实例字段（primaryLayer / left /
		// zoomNumer …）时，成员表在类上、值在 objthis 上；直接退 void 会让
		// 下一步 `primaryLayer.xxx` 变成「(void) to Object」，真包的
		// react.tjs / AfterInit 整条链就是这么断的。
		if(membername && objthis && objthis != this)
		{
			tTJSVariant tmp;
			tjs_error ihr = objthis->PropGet(0, membername, hint, &tmp, objthis);
			if(TJS_SUCCEEDED(ihr) && tmp.Type() != tvtVoid)
			{
				if(result) *result = tmp;
				return TJS_S_OK;
			}
		}
		// 先试全局同名（类体里 `var x = SomeGlobalClass;` 这种读法很常见），
		// 真的没有再退回 void。
		if(membername && GalBoxClassResolveHook)
		{
			tTJSVariant tmp;
			if(GalBoxClassResolveHook(membername, &tmp))
			{
				if(result) *result = tmp;
				return TJS_S_OK;
			}
		}
		GalBoxLastMissName = membername;
		GalBoxLastMissCtx = Name;
		{
			static int __dbglen = -1;
			if(__dbglen < 0) __dbglen = getenv("GALBOX_CALL_DBG") ? 1 : 0;
			if(__dbglen) fprintf(stderr, "[lenient] %ls in ctx=%ls\n",
				membername ? membername : L"(null)", Name ? Name : L"(null)");
		}
		if(result) result->Clear();
		return TJS_S_OK;
	}
	return hr;

}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD  tTJSInterCodeContext::PropSet(tjs_uint32 flag,
	const tjs_char *membername, tjs_uint32 *hint,
		const tTJSVariant *param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		if(ContextType == ctProperty)
		{
			// executed as a property setter
			if(PropSetter)
				return PropSetter->FuncCall(0, NULL, NULL, NULL, 1,
					const_cast<tTJSVariant **>(&param), objthis);
			else if(GalBoxLenientClassPropGet)
			{
				// M103（兼容模式）：原版里这些是原生类的可写属性，我们的骨架
				// 只声明了 getter。真包 multilang.tjs 在 setter 里对
				// GamePadBindDialogList 这类只读属性赋值，严格报错会让整条
				// Initialize 断掉。兼容模式下把写入变成 no-op（只影响 UI 文案）。
				return TJS_S_OK;
			}
			else
				return TJS_E_ACCESSDENYED;

				// WARNING!! const tTJSVariant ** -> tTJSVariant** force casting
		}
	}

	tjs_error hr;
	if(membername != NULL && ContextType == ctClass && SuperClassGetter)
	{
		tjs_uint32 pseudo_flag =
			(flag & TJS_IGNOREPROP) ? flag : (flag &~ TJS_MEMBERENSURE);
			// member ensuring is temporarily disabled unless TJS_IGNOREPROP

		hr = inherited::PropSet(pseudo_flag, membername, hint, param,
			objthis);
		if(hr == TJS_E_MEMBERNOTFOUND)
		{
			TJS_DO_SUPERCLASS_PROXY_BEGIN
				hr = clo.PropSet(pseudo_flag, membername, hint, param,
					objthis);
			TJS_DO_SUPERCLASS_PROXY_END
		}
		
		if(hr == TJS_E_MEMBERNOTFOUND && (flag & TJS_MEMBERENSURE))
		{
			// re-ensure the member for "this" object
			hr = inherited::PropSet(flag, membername, hint, param,
				objthis);
		}
	}
	else
	{
		hr = inherited::PropSet(flag, membername, hint, param,
			objthis);
	}

	// M108（兼容模式）：类上下文里写一个实例成员（真包 LogWindow.tjs 的
	// `borderStyle = bsNone` 这种写在类体/方法里的裸赋值）在原版落到原生
	// 类上是有意义的；我们的骨架类对象上没有这个成员，严格模式会抛
	// member-not-found。兼容模式下当作 no-op 放行，只影响窗口边框样式。
	if(hr == TJS_E_MEMBERNOTFOUND && GalBoxLenientClassPropGet)
	{
		// M113：不再限定 ctClass。真包 LogWindow.tjs 的 borderStyle 赋值走
		// 的是别种上下文（实例/属性 setter 里的裸赋值），严格报错会把
		// dragutil / main/custom 整条链打断。兼容模式下把「写给不存在的
		// 成员」一律当 no-op：这些基本都是窗口边框、UI 细节开关。
		if (gOpRingOn)
			std::fprintf(stderr, "[voidset2] %ls ctx=%d\n",
			             membername ? membername : TJS_W(""),
			             (int)ContextType);
		return TJS_S_OK;
	}

	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD  tTJSInterCodeContext::CreateNew(tjs_uint32 flag,
	const tjs_char * membername, tjs_uint32 *hint,
	iTJSDispatch2 **result, tjs_int numparams,
	tTJSVariant **param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		if(ContextType != ctClass) return TJS_E_INVALIDTYPE;
		{
			static int __dbgnew = -1;
			if(__dbgnew < 0) __dbgnew = getenv("GALBOX_CALL_DBG") ? 1 : 0;
			if(__dbgnew) fprintf(stderr, "[new] %ls numparams=%d\n",
				Name ? Name : L"(null)", (int)numparams);
		}

		iTJSDispatch2 *dsp = new inherited();

		try
		{
			// M81: 登记类名（TJS2 的实例反查类要用它）
			tTJSVariant clsname(Name);
			dsp->ClassInstanceInfo(TJS_CII_ADD, 0, &clsname);
			// M232：实例记住类上下文（`this._thisClass`），类级静态变量存这里
			if(tTJSCustomObject *co = dynamic_cast<tTJSCustomObject*>(dsp))
				co->GalBoxSetThisClass(this);
			ExecuteAsFunction(dsp, NULL, 0, NULL, 0);
			FuncCall(0, Name, NULL, NULL, numparams, param, dsp);
		}
		catch(...)
		{
			dsp->Release();
			throw;
		}

		*result = dsp;
		return TJS_S_OK;
	}

	tjs_error hr = inherited::CreateNew(flag, membername, hint,
		result, numparams, param,
		objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.CreateNew(flag, membername, hint, result, numparams, param,
				objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD  tTJSInterCodeContext::IsInstanceOf(tjs_uint32 flag,
	const tjs_char *membername, tjs_uint32 *hint, const tjs_char *classname,
		iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		switch(ContextType)
		{
		case ctTopLevel:
		case ctPropertySetter:
		case ctPropertyGetter:
		case ctSuperClassGetter:
			break;

		case ctFunction:
		case ctExprFunction:
			if(!TJS_strcmp(classname, TJS_W("Function"))) return TJS_S_TRUE;
			break;

		case ctProperty:
			if(!TJS_strcmp(classname, TJS_W("Property"))) return TJS_S_TRUE;
			break;
			
		case ctClass:
			if(!TJS_strcmp(classname, TJS_W("Class"))) return TJS_S_TRUE;
			break;
		}
	}

	tjs_error hr = inherited::IsInstanceOf(flag, membername, hint,
		classname, objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.IsInstanceOf(flag, membername, hint, classname, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSInterCodeContext::GetCount(tjs_int *result, const tjs_char *membername,
		tjs_uint32 *hint, iTJSDispatch2 *objthis)
{
	tjs_error hr = inherited::GetCount(result, membername, hint,
		objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.GetCount(result, membername, hint, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;

}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSInterCodeContext::DeleteMember(tjs_uint32 flag, const tjs_char *membername,
		tjs_uint32 *hint,  iTJSDispatch2 *objthis)
{
	tjs_error hr = inherited::DeleteMember(flag, membername, hint,
		objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.DeleteMember(flag, membername, hint, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSInterCodeContext::Invalidate(tjs_uint32 flag, const tjs_char *membername,
		tjs_uint32 *hint, iTJSDispatch2 *objthis)
{
	tjs_error hr = inherited::Invalidate(flag, membername, hint,
		objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.Invalidate(flag, membername, hint, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSInterCodeContext::IsValid(tjs_uint32 flag, const tjs_char *membername,
		tjs_uint32 *hint, iTJSDispatch2 *objthis)
{
	tjs_error hr = inherited::IsValid(flag, membername, hint,
		objthis);

	if(membername != NULL && hr == TJS_E_MEMBERNOTFOUND &&
		ContextType == ctClass && SuperClassGetter)
	{
		// look up super class
		TJS_DO_SUPERCLASS_PROXY_BEGIN
			hr = clo.IsValid(flag, membername, hint, objthis);
		TJS_DO_SUPERCLASS_PROXY_END
	}
	return hr;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSInterCodeContext::Operation(tjs_uint32 flag, const tjs_char *membername,
		tjs_uint32 *hint, tTJSVariant *result,
			const tTJSVariant *param,	iTJSDispatch2 *objthis)
{
	if(membername == NULL)
	{
		if(ContextType == ctProperty)
		{
			// operation for property object
			return tTJSDispatch::Operation(flag, membername, hint, result, param,
				objthis);
		}
		else
		{
			return inherited::Operation(flag, membername, hint, result, param,
				objthis);
		}
	}

	tjs_error hr;

	if(membername != NULL && ContextType == ctClass && SuperClassGetter)
	{
		tjs_uint32 pseudo_flag =
			(flag & TJS_IGNOREPROP) ? flag : (flag &~ TJS_MEMBERENSURE);

		tjs_error hr = inherited::Operation(pseudo_flag, membername, hint,
			result, param, objthis);

		if(hr == TJS_E_MEMBERNOTFOUND)
		{
			// look up super class
			TJS_DO_SUPERCLASS_PROXY_BEGIN
				hr = clo.Operation(pseudo_flag, membername, hint, result, param,
					objthis);
			TJS_DO_SUPERCLASS_PROXY_END
		}

		if(hr == TJS_E_MEMBERNOTFOUND)
			hr = inherited::Operation(flag, membername, hint, result,
				param, objthis);

		return hr;
	}
	else
	{
		return inherited::Operation(flag, membername, hint, result, param,
			objthis);
	}
}
//---------------------------------------------------------------------------

}

//---------------------------------------------------------------------------
// 全局包装：HostBridge 里的 Debug.callStackDepth 是全局作用域的匿名命名空间
// 类，不能直接引用 TJS:: 里的函数（第一版没加这层，链接期 undefined
// reference GalBoxExecDepthRef()）。
int GalBoxExecDepth() { return TJS::GalBoxExecDepthRef(); }
