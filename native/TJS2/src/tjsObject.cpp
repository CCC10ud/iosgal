//---------------------------------------------------------------------------
/*
	TJS2 Script Engine
	Copyright (C) 2000 W.Dee <dee@kikyou.info> and contributors

	See details of license at "license.txt"
*/
//---------------------------------------------------------------------------
// TJS2 "Object" class implementation
//---------------------------------------------------------------------------
#include <cstdio>
#include <cstdlib>
#include "tjsCommHead.h"

#include "tjsObject.h"
#include "tjsUtils.h"
#include "tjsNative.h"
#include "tjsArray.h"
#include "tjsHashSearch.h"
#include "tjsGlobalStringMap.h"
#include "tjsDebug.h"

//---------------------------------------------------------------------------
// M127e：属性 setter 重入保护（GalBox）
//
// 真包（千恋＊万花 全脚本切片）会撞上 `SystemConfig.quickMenuPrevScn` 这个
// 「代理属性」：它的 setter 在自身上再写同名属性，于是
//   PropSetByVS → setter 上下文 → SetPropertyDirect → PropSetByVS → …
// 无限套下去，把宿主栈打穿成 SIGSEGV —— iOS 上就是闪退。
// 只靠「执行上下文深度上限」不够：setter 里的 try/catch 会把深度异常吞掉
// 再继续递归。这里对「同一个对象 + 同一个成员名的 setter 还在栈上」直接判死，
// 抛脚本异常让错误链去报，不让宿主崩。
//
// 比的是**字符串内容**而不是指针：同名成员每一层可能是不同的
// tTJSVariantString 实例。
namespace {
class GalBoxPropSetGuard {
public:
	static const int kMax = 32;
	static const int kNameLen = 160;
	// 返回值：0 = 正常（未压栈，可能是满栈）/ 1 = 已压栈 / -1 = 自身重入
	static int Enter(void *obj, const tjs_char *name)
	{
		if(!name) return 0;
		for(int i = 0; i < Depth(); i++)
		{
			if(Objs()[i] == obj && TJS_strcmp(Names()[i], name) == 0)
				return -1;
		}
		if(Depth() >= kMax) return 0;
		int d = Depth();
		Objs()[d] = obj;
		int k = 0;
		for(; name[k] && k < kNameLen - 1; k++) Names()[d][k] = name[k];
		Names()[d][k] = 0;
		SetDepth(d + 1);
		return 1;
	}
	static void Leave(int pushed)
	{
		if(pushed == 1 && Depth() > 0) SetDepth(Depth() - 1);
	}
private:
	static void **Objs() { static void *arr[kMax]; return arr; }
	static tjs_char (*Names())[kNameLen] { static tjs_char arr[kMax][kNameLen]; return arr; }
	static int &Depth() { static int d = 0; return d; }
	static void SetDepth(int v) { Depth() = v; }
};
} // namespace



namespace TJS
{
const tjs_char *GalBoxLastPropName = nullptr;

// tjsInterCodeExec.cpp（M129 诊断）
const tjs_char **GalBoxCtxRingExtern();
bool GalBoxInTagExtract();
extern bool GalBoxLenientClassPropGet;

// M105：foreach 的回调包装：把 EnumMembers 的 (name,flags,value) 转成 cb(name,value)
class tTJSForeachFunction : public tTJSNativeFunction
{
	tTJSVariantClosure Callback;
public:
	tTJSForeachFunction(const tTJSVariantClosure &cb)
		: tTJSNativeFunction(TJS_W("foreach")), Callback(cb)
	{
		Callback.AddRef();
	}
	~tTJSForeachFunction()
	{
		Callback.Release();
	}
	tjs_error TJS_INTF_METHOD Process(tTJSVariant *result, tjs_int numparams,
		tTJSVariant **param, iTJSDispatch2 *objthis)
	{
		if(result) result->Clear();
		return TJS_S_OK;
	}
	tjs_error TJS_INTF_METHOD FuncCall(tjs_uint32 flag, const tjs_char *membername,
		tjs_uint32 *hint, tTJSVariant *result, tjs_int numparams, tTJSVariant **param,
		iTJSDispatch2 *objthis)
	{
		if(numparams < 3)
		{
			if(result) *result = (tjs_int)0;
			return TJS_S_OK;
		}
		tTJSVariant args[2];
		args[0] = *param[0];
		args[1] = *param[2];
		tTJSVariant *ap[2] = { &args[0], &args[1] };
		tjs_error hr = Callback.FuncCall(0, NULL, NULL, NULL, 2, ap, Callback.ObjThis);
		if(result) *result = (tjs_int)(TJS_FAILED(hr) ? 0 : 1);
		return TJS_S_OK;
	}
};

extern const tjs_char *GalBoxCurCtx;
// M99：TJS2 允许 `instance.类名` 取到类对象（真包 Voice.tjs 用
// super.WaveSoundBuffer 这种写法拿基类）。我们的 ClassInstanceInfo 只存了
// 名字没存对象，这里让宿主注入一个「按名字查全局」的解析钩子。
bool (*GalBoxClassResolveHook)(const tjs_char *name, tTJSVariant *out) = NULL;


// M84：TJS2 的内置伪成员 func.setCallMissing(flag)。真包 Utils.tjs 用它把
// 「调用不存在的成员」转发给 missing 处理器；我们只实现 flag 语义，转发逻辑
// 由 tTJSCustomObject 里已有的 CallMissing 分支负责。
class tTJSSetCallMissingFunction : public tTJSNativeFunction
{
public:
	tTJSSetCallMissingFunction()
		: tTJSNativeFunction(TJS_W("setCallMissing")) {}

protected:
	tjs_error Process(tTJSVariant *result, tjs_int numparams,
		tTJSVariant **param, iTJSDispatch2 *objthis)
	{
		if(numparams < 1) return TJS_E_BADPARAMCOUNT;
		tTJSCustomObject *co = dynamic_cast<tTJSCustomObject*>(objthis);
		if(!co) return TJS_E_INVALIDTYPE;
		// 参数可能是整数标志，也可能是处理器对象：只有明确的 0 才算关闭，
		// 其余一律当成「打开」（直接转 int 会对 object 抛类型转换错）。
		bool on = true;
		if(numparams >= 1)
		{
			if(param[0]->Type() == tvtInteger) on = (tjs_int)*param[0] != 0;
			else if(param[0]->Type() == tvtReal) on = (tjs_real)*param[0] != 0;
		}
		co->GalBoxSetCallMissing(on);
		if(result) result->Clear();
		return TJS_S_OK;
	}
};

static tTJSSetCallMissingFunction *GetSetCallMissingFunction()
{
	static tTJSSetCallMissingFunction *fn = NULL;
	if(!fn)
	{
		fn = new tTJSSetCallMissingFunction();
		fn->AddRef();
	}
	return fn;
}



//---------------------------------------------------------------------------
// utility functions
//---------------------------------------------------------------------------
//---------------------------------------------------------------------------
void TJSDoVariantOperation(tjs_int op, tTJSVariant &target, const tTJSVariant *param)
{
	switch(op)
	{
	case TJS_OP_BAND:
		target.operator &= (*param);
		return;
	case TJS_OP_BOR:
		target.operator |= (*param);
		return;
	case TJS_OP_BXOR:
		target.operator ^= (*param);
		return;
	case TJS_OP_SUB:
		target.operator -= (*param);
		return;
	case TJS_OP_ADD:
		target.operator += (*param);
		return;
	case TJS_OP_MOD:
		target.operator %= (*param);
		return;
	case TJS_OP_DIV:
		target.operator /= (*param);
		return;
	case TJS_OP_IDIV:
		target.idivequal(*param);
		return;
	case TJS_OP_MUL:
		target.operator *= (*param);
		return;
	case TJS_OP_LOR:
		target.logicalorequal(*param);
		return;
	case TJS_OP_LAND:
		target.logicalandequal(*param);
		return;
	case TJS_OP_SAR:
		target.operator >>= (*param);
		return;
	case TJS_OP_SAL:
		target.operator <<= (*param);
		return;
	case TJS_OP_SR:
		target.rbitshiftequal(*param);
		return;
	case TJS_OP_INC:
		target.increment();
		return;
	case TJS_OP_DEC:
		target.decrement();
		return;
	}

}
//---------------------------------------------------------------------------




/*[C*/
//---------------------------------------------------------------------------
// tTJSDispatch
//---------------------------------------------------------------------------
tTJSDispatch::tTJSDispatch()
{
	BeforeDestructionCalled = false;
	RefCount = 1;
#ifdef TVP_IN_PLUGIN_STUB // TVP plug-in support
	TVPPluginGlobalRefCount++;
#endif
}
//---------------------------------------------------------------------------
tTJSDispatch::~tTJSDispatch()
{
	if(!BeforeDestructionCalled)
	{
		BeforeDestructionCalled = true;
		BeforeDestruction();
	}
}
//---------------------------------------------------------------------------
tjs_uint TJS_INTF_METHOD  tTJSDispatch::AddRef(void)
{
#ifdef TVP_IN_PLUGIN_STUB // TVP plug-in support
	TVPPluginGlobalRefCount++;
#endif
	return ++RefCount;
}
//---------------------------------------------------------------------------
tjs_uint TJS_INTF_METHOD  tTJSDispatch::Release(void)
{
#ifdef TVP_IN_PLUGIN_STUB // TVP plug-in support
	TVPPluginGlobalRefCount--;
#endif
	if(RefCount == 1) // avoid to call "BeforeDestruction" with RefCount == 0
	{
		// object destruction
		if(!BeforeDestructionCalled)
		{
			BeforeDestructionCalled = true;
			BeforeDestruction();
		}

		if(RefCount == 1) // really ready to destruct ?
		{
			delete this;
			return 0;
		}
	}
	return --RefCount;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::FuncCallByNum(
		tjs_uint32 flag,
		tjs_int num,
		tTJSVariant *result,
		tjs_int numparams,
		tTJSVariant **param,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return FuncCall(flag, buf, NULL, result, numparams, param, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::PropGetByNum(
		tjs_uint32 flag,
		tjs_int num,
		tTJSVariant *result,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return PropGet(flag, buf, NULL, result, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::PropSetByNum(
		tjs_uint32 flag,
		tjs_int num,
		const tTJSVariant *param,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return PropSet(flag, buf, NULL, param, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::GetCountByNum(
		tjs_int *result,
		tjs_int num,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return GetCount(result, buf, NULL, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::DeleteMemberByNum(
		tjs_uint32 flag,
		tjs_int num,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return DeleteMember(flag, buf, NULL, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::InvalidateByNum(
		tjs_uint32 flag,
		tjs_int num,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return Invalidate(flag, buf, NULL, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::IsValidByNum(
		tjs_uint32 flag,
		tjs_int num,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return IsValid(flag, buf, NULL, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::CreateNewByNum(
		tjs_uint32 flag,
		tjs_int num,
		iTJSDispatch2 **result,
		tjs_int numparams,
		tTJSVariant **param,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return CreateNew(flag, buf, NULL, result, numparams, param, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::IsInstanceOfByNum(
		tjs_uint32 flag,
		tjs_int num,
		const tjs_char *classname,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return IsInstanceOf(flag, buf, NULL, classname, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::OperationByNum(
		tjs_uint32 flag,
		tjs_int num,
		tTJSVariant *result,
		const tTJSVariant *param,
		iTJSDispatch2 *objthis
		)
{
	tjs_char buf[34];
	TJS_int_to_str(num, buf);
	return Operation(flag, buf, NULL, result, param, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
	tTJSDispatch::Operation(
		tjs_uint32 flag,
		const tjs_char *membername,
		tjs_uint32 *hint,
		tTJSVariant *result,
		const tTJSVariant *param,
		iTJSDispatch2 *objthis
	)
{
	tjs_uint32 op = flag & TJS_OP_MASK;

	if(op!=TJS_OP_INC && op!=TJS_OP_DEC && param == NULL)
		return TJS_E_INVALIDPARAM;

	if(op<TJS_OP_MIN || op>TJS_OP_MAX)
		return TJS_E_INVALIDPARAM;

	tTJSVariant tmp;
	tjs_error hr;
	hr = PropGet(0, membername, hint, &tmp, objthis);
	if(TJS_FAILED(hr)) return hr;

	TJSDoVariantOperation(op, tmp, param);

	hr = PropSet(0, membername, hint, &tmp, objthis);
	if(TJS_FAILED(hr)) return hr;

	if(result) result->CopyRef(tmp);

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
/*C]*/





//---------------------------------------------------------------------------
// property object to get/set missing member
//---------------------------------------------------------------------------
class tTJSSimpleGetSetProperty : public tTJSDispatch
{
private:
	tTJSVariant &Value;

public:
	tTJSSimpleGetSetProperty(tTJSVariant &value) : tTJSDispatch(), Value(value)
	{
	};

	tjs_error TJS_INTF_METHOD
	PropGet(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	 tTJSVariant *result,
		iTJSDispatch2 *objthis)
	{
		if(membername) return TJS_E_MEMBERNOTFOUND;
		if(result) *result = Value;
		return TJS_S_OK;
	}


	tjs_error TJS_INTF_METHOD
	PropSet(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	 const tTJSVariant *param,
		iTJSDispatch2 *objthis)
	{
		if(membername) return TJS_E_MEMBERNOTFOUND;
		Value = *param;
		return TJS_S_OK;
	}

	tjs_error TJS_INTF_METHOD
	PropSetByVS(tjs_uint32 flag, tTJSVariantString *membername,
		const tTJSVariant *param, iTJSDispatch2 *objthis)
	{
		if(membername) return TJS_E_MEMBERNOTFOUND;
		Value = *param;
		return TJS_S_OK;
	}

};
//---------------------------------------------------------------------------


//---------------------------------------------------------------------------
// magic number for rebuilding hash
//---------------------------------------------------------------------------
static tjs_uint TJSGlobalRebuildHashMagic = 0;
void TJSDoRehash() { TJSGlobalRebuildHashMagic ++; }
//---------------------------------------------------------------------------



//---------------------------------------------------------------------------
// tTJSCustomObject
//---------------------------------------------------------------------------
tjs_int TJSObjectHashBitsLimit = 32;
static ttstr FinalizeName;
static ttstr MissingName;
//---------------------------------------------------------------------------
void tTJSCustomObject::tTJSSymbolData::ReShare()
{
	// search shared string map using TJSMapGlobalStringMap,
	// and share the name string (if it can)
	if(Name)
	{
		ttstr name(Name);
		Name->Release(), Name = NULL;
		name = TJSMapGlobalStringMap(name);
		Name = name.AsVariantStringNoAddRef();
		Name->AddRef();
	}
}
//---------------------------------------------------------------------------

//---------------------------------------------------------------------------
tTJSCustomObject::tTJSCustomObject(tjs_int hashbits)
{
	if(TJSObjectHashMapEnabled()) TJSAddObjectHashRecord(this);
	Count = 0;
	RebuildHashMagic = TJSGlobalRebuildHashMagic;
	if(hashbits > TJSObjectHashBitsLimit) hashbits = TJSObjectHashBitsLimit;
	HashSize = (1 << hashbits);
	HashMask = HashSize - 1;
	Symbols = new tTJSSymbolData[HashSize];
	memset(Symbols, 0, sizeof(tTJSSymbolData) * HashSize);
	IsInvalidated = false;
	IsInvalidating = false;
	CallFinalize = true;
	CallMissing = false;
	ProsessingMissing = false;
	if(FinalizeName.IsEmpty())
	{
		// first time; initialize 'finalize' name and 'missing' name
		FinalizeName = TJSMapGlobalStringMap(TJS_W("finalize"));
		MissingName  = TJSMapGlobalStringMap(TJS_W("missing"));
	}
	finalize_name = FinalizeName;
	missing_name = MissingName;
	for(tjs_int i=0; i<TJS_MAX_NATIVE_CLASS; i++)
		ClassIDs[i] = (tjs_int32)-1;
}
//---------------------------------------------------------------------------
tTJSCustomObject::~tTJSCustomObject()
{
	for(tjs_int i=TJS_MAX_NATIVE_CLASS-1; i>=0; i--)
	{
		if(ClassIDs[i]!=-1)
		{
			if(ClassInstances[i]) ClassInstances[i]->Destruct();
		}
	}
	delete [] Symbols;
	if(TJSObjectHashMapEnabled()) TJSRemoveObjectHashRecord(this);
}
//---------------------------------------------------------------------------
void tTJSCustomObject::_Finalize(void)
{
	if(IsInvalidating) return; // to avoid re-entrance
	IsInvalidating = true;
	try
	{
		if(!IsInvalidated)
		{
			Finalize();
			IsInvalidated = true;
		}
	}
	catch(...)
	{
		IsInvalidating = false;
		throw;
	}
	IsInvalidating = false;
}

//---------------------------------------------------------------------------
void tTJSCustomObject::Finalize(void)
{
	// call this object's "finalize"
	if(CallFinalize)
	{
		FuncCall(0, finalize_name.c_str(), finalize_name.GetHint(), NULL, 0,
			NULL, this);
	}

	for(tjs_int i=TJS_MAX_NATIVE_CLASS-1; i>=0; i--)
	{
		if(ClassIDs[i]!=-1)
		{
			if(ClassInstances[i]) ClassInstances[i]->Invalidate();
		}
	}
	DeleteAllMembers();
}
//---------------------------------------------------------------------------
void tTJSCustomObject::BeforeDestruction(void)
{
	if(TJSObjectHashMapEnabled())
		TJSSetObjectHashFlag(this, TJS_OHMF_DELETING, TJS_OHMF_SET);
	_Finalize();
}
//---------------------------------------------------------------------------
bool tTJSCustomObject::CallGetMissing(const tjs_char *name, tTJSVariant &result)
{
	// GalBox：这里的调用约定改成了**脚本习惯的单参数** `missing(name)`。
	//
	// 上游 Kirikiri 的做法是传 (get?, name, propObj) 三件套，让处理器往 prop
	// 里写值；但那套约定在纯 TJS 脚本里没法表达「往无名成员写值」，而 KAGEX
	// 的 `missing` 全是脚本方法。实测（M129）：真包调 `stub.toggle` 时，
	// 我们的 `function missing(nm)` 收到的 nm 是 0 —— 也就是三件套里的
	// `false`。改成单参数后，处理器直接返回值本身，void 视为「还是没有」。
	if(ProsessingMissing) return false;
	ProsessingMissing = true;
	bool res = false;
	try
	{
		tTJSVariant args[1];
		args[0] = name;
		tTJSVariant *pargs[1] = {args + 0};
		tTJSVariant funcresult;
		tjs_error er =
			FuncCall(0, missing_name.c_str(), missing_name.GetHint(), &funcresult,
				1, pargs, this);
		if(!TJS_FAILED(er) && funcresult.Type() != tvtVoid)
		{
			result = funcresult;
			res = true;
		}
	}
	catch(...)
	{
		ProsessingMissing = false;
		throw;
	}
	ProsessingMissing = false;
	return res;
}
//---------------------------------------------------------------------------
bool tTJSCustomObject::CallSetMissing(const tjs_char *name, const tTJSVariant &value)
{
	// 同 CallGetMissing：单参数改双参数 `missing(name, value)`，
	// 处理器返回值非 void/非 0 视为「已处理」。
	if(ProsessingMissing) return false;
	ProsessingMissing = true;
	bool res = false;
	try
	{
		tTJSVariant args[2];
		args[0] = name;
		args[1] = value;
		tTJSVariant *pargs[2] = {args + 0, args + 1};
		tTJSVariant funcresult;
		tjs_error er =
			FuncCall(0, missing_name.c_str(), missing_name.GetHint(), &funcresult,
				2, pargs, this);
		if(!TJS_FAILED(er) && funcresult.Type() != tvtVoid)
			res = true;
	}
	catch(...)
	{
		ProsessingMissing = false;
		throw;
	}
	ProsessingMissing = false;
	return res;
}
//---------------------------------------------------------------------------
tTJSCustomObject::tTJSSymbolData * tTJSCustomObject::Add(const tjs_char * name,
	tjs_uint32 *hint)
{
	// add a data element named "name".
	// return existing element if the element named "name" is already alive.

	if(name == NULL)
	{
		return NULL;
	}

	tTJSSymbolData *data;
	data = Find(name, hint);
	if(data)
	{
		// the element is already alive
		return data;
	}

	tjs_uint32 hash;
	if(hint && *hint)
		hash = *hint;  // hint must be hash because of previous calling of "Find"
	else
		hash = tTJSHashFunc<tjs_char *>::Make(name);

	tTJSSymbolData *lv1 = Symbols + (hash & HashMask);

	if((lv1->SymFlags & TJS_SYMBOL_USING))
	{
		// lv1 is using
		// make a chain and insert it after lv1

		data = new tTJSSymbolData;

		data->SelfClear();

		data->Next = lv1->Next;
		lv1->Next = data;

		data->SetName(name, hash);
		data->SymFlags |= TJS_SYMBOL_USING;
	}
	else
	{
		// lv1 is unused
		if(!(lv1->SymFlags & TJS_SYMBOL_INIT))
		{
			lv1->SelfClear();
		}

		lv1->SetName(name, hash);
		lv1->SymFlags |= TJS_SYMBOL_USING;
		data = lv1;
	}

	Count++;


	return data;

}
//---------------------------------------------------------------------------
tTJSCustomObject::tTJSSymbolData * tTJSCustomObject::Add(tTJSVariantString * name)
{
	// tTJSVariantString version of above

	if(name == NULL)
	{
		return NULL;
	}

	tTJSSymbolData *data;
	data = Find((const tjs_char *)(*name), name->GetHint());
	if(data)
	{
		// the element is already alive
		return data;
	}

	tjs_uint32 hash;
	if(*(name->GetHint()))
		hash = *(name->GetHint());  // hint must be hash because of previous calling of "Find"
	else
		hash = tTJSHashFunc<tjs_char *>::Make((const tjs_char *)(*name));

	tTJSSymbolData *lv1 = Symbols + (hash & HashMask);

	if((lv1->SymFlags & TJS_SYMBOL_USING))
	{
		// lv1 is using
		// make a chain and insert it after lv1

		data = new tTJSSymbolData;

		data->SelfClear();

		data->Next = lv1->Next;
		lv1->Next = data;

		data->SetName(name, hash);
		data->SymFlags |= TJS_SYMBOL_USING;
	}
	else
	{
		// lv1 is unused
		if(!(lv1->SymFlags & TJS_SYMBOL_INIT))
		{
			lv1->SelfClear();
		}

		lv1->SetName(name, hash);
		lv1->SymFlags |= TJS_SYMBOL_USING;
		data = lv1;
	}

	Count++;


	return data;
}
//---------------------------------------------------------------------------
tTJSCustomObject::tTJSSymbolData * tTJSCustomObject::AddTo(tTJSVariantString *name,
		tTJSSymbolData *newdata, tjs_int newhashmask)
{
	// similar to Add, except for adding member to new hash space.
	if(name == NULL)
	{
		return NULL;
	}

	// at this point, the member must not exist in destination hash space

	tjs_uint32 hash;
	hash = tTJSHashFunc<tjs_char *>::Make((const tjs_char *)(*name));

	tTJSSymbolData *lv1 = newdata + (hash & newhashmask);
	tTJSSymbolData *data;

	if((lv1->SymFlags & TJS_SYMBOL_USING))
	{
		// lv1 is using
		// make a chain and insert it after lv1

		data = new tTJSSymbolData;

		data->SelfClear();

		data->Next = lv1->Next;
		lv1->Next = data;

		data->SetName(name, hash);
		data->SymFlags |= TJS_SYMBOL_USING;
	}
	else
	{
		// lv1 is unused
		if(!(lv1->SymFlags & TJS_SYMBOL_INIT))
		{
			lv1->SelfClear();
		}

		lv1->SetName(name, hash);
		lv1->SymFlags |= TJS_SYMBOL_USING;
		data = lv1;
	}

	// count is not incremented

	return data;
}
//---------------------------------------------------------------------------
#define GetValue(x) (*((tTJSVariant *)(&(x->Value))))
//---------------------------------------------------------------------------
void tTJSCustomObject::RebuildHash()
{
	RebuildHash( Count );
}
//---------------------------------------------------------------------------
void tTJSCustomObject::RebuildHash( tjs_int requestcount )
{
	// rebuild hash table
	RebuildHashMagic = TJSGlobalRebuildHashMagic;

	// decide new hash table size

	tjs_int r, v = requestcount;
	if(v & 0xffff0000) r = 16, v >>= 16; else r = 0;
	if(v & 0xff00) r += 8, v >>= 8;
	if(v & 0xf0) r += 4, v >>= 4;
	v<<=1;
	tjs_int newhashbits = r + ((0xffffaa50 >> v) &0x03) + 2;
	if(newhashbits > TJSObjectHashBitsLimit) newhashbits = TJSObjectHashBitsLimit;
	tjs_int newhashsize = (1 << newhashbits);


	if(newhashsize == HashSize) return;

	tjs_int newhashmask = newhashsize - 1;
	tjs_int orgcount = Count;

	// allocate new hash space
	tTJSSymbolData *newsymbols = new tTJSSymbolData[newhashsize];


	// enumerate current symbol and push to new hash space

	try
	{
		memset(newsymbols, 0, sizeof(tTJSSymbolData) * newhashsize);
		tjs_int i;
		tTJSSymbolData * lv1 = Symbols;
		tTJSSymbolData * lv1lim = lv1 + HashSize;
		for(; lv1 < lv1lim; lv1++)
		{
			tTJSSymbolData * d = lv1->Next;
			while(d)
			{
				tTJSSymbolData * nextd = d->Next;
				if(d->SymFlags & TJS_SYMBOL_USING)
				{
//					d->ReShare();
					tTJSSymbolData *data = AddTo(d->Name, newsymbols, newhashmask);
					if(data)
					{
						GetValue(data).CopyRef(*(tTJSVariant*)(&(d->Value)));
						data->SymFlags &= ~ (TJS_SYMBOL_HIDDEN | TJS_SYMBOL_STATIC);
						data->SymFlags |= d->SymFlags & (TJS_SYMBOL_HIDDEN | TJS_SYMBOL_STATIC);
						CheckObjectClosureAdd(GetValue(data));
					}
				}
				d = nextd;
			}

			if(lv1->SymFlags & TJS_SYMBOL_USING)
			{
//				lv1->ReShare();
				tTJSSymbolData *data = AddTo(lv1->Name, newsymbols, newhashmask);
				if(data)
				{
					GetValue(data).CopyRef(*(tTJSVariant*)(&(lv1->Value)));
					data->SymFlags &= ~ (TJS_SYMBOL_HIDDEN | TJS_SYMBOL_STATIC);
					data->SymFlags |= lv1->SymFlags & (TJS_SYMBOL_HIDDEN | TJS_SYMBOL_STATIC);
					CheckObjectClosureAdd(GetValue(data));
				}
			}
		}
	}
	catch(...)
	{
		// recover
		tjs_int _HashMask = HashMask;
		tjs_int _HashSize = HashSize;
		tTJSSymbolData * _Symbols = Symbols;

		Symbols = newsymbols;
		HashSize = newhashsize;
		HashMask = newhashmask;

		DeleteAllMembers();
		delete [] Symbols;

		HashMask = _HashMask;
		HashSize = _HashSize;
		Symbols = _Symbols;
		Count = orgcount;

		throw;
	}

	// delete all current members
	DeleteAllMembers();
	delete [] Symbols;

	// assign new members
	Symbols = newsymbols;
	HashSize = newhashsize;
	HashMask = newhashmask;
	Count = orgcount;
}
//---------------------------------------------------------------------------
bool tTJSCustomObject::DeleteByName(const tjs_char * name, tjs_uint32 *hint)
{
	// TODO: utilize hint
	// find an element named "name" and deletes it
	tjs_uint32 hash = tTJSHashFunc<tjs_char *>::Make(name);
	tTJSSymbolData * lv1 = Symbols + (hash & HashMask);

	if(!(lv1->SymFlags & TJS_SYMBOL_USING) && lv1->Next== NULL)
		return false; // not found

	if((lv1->SymFlags & TJS_SYMBOL_USING) && lv1->NameMatch(name))
	{
		// mark the element place as "unused"
		CheckObjectClosureRemove(*(tTJSVariant*)(&(lv1->Value)));
		lv1->PostClear();
		Count--;
		return true;
	}

	// chain processing
	tTJSSymbolData * d = lv1->Next;
	tTJSSymbolData * prevd = lv1;
	while(d)
	{
		if((d->SymFlags & TJS_SYMBOL_USING) && d->Hash == hash)
		{
			if(d->NameMatch(name))
			{
				// sever from the chain
				prevd->Next = d->Next;
				CheckObjectClosureRemove(*(tTJSVariant*)(&(d->Value)));
				d->Destory();

				delete d;

				Count--;
				return true;
			}
		}
		prevd = d;
		d = d->Next;
	}

	return false;
}
//---------------------------------------------------------------------------
void tTJSCustomObject::DeleteAllMembers(void)
{
	// delete all members
	if(Count <= 10) return _DeleteAllMembers();

	std::vector<iTJSDispatch2*> vector;
	try
	{
		tTJSSymbolData * lv1, *lv1lim;

		// list all members up that hold object
		lv1 = Symbols;
		lv1lim = lv1 + HashSize;
		for(; lv1 < lv1lim; lv1++)
		{
			tTJSSymbolData * d = lv1->Next;
			while(d)
			{
				tTJSSymbolData * nextd = d->Next;
				if(d->SymFlags & TJS_SYMBOL_USING)
				{
					if(((tTJSVariant*)(&(d->Value)))->Type() == tvtObject)
					{
						CheckObjectClosureRemove(*(tTJSVariant*)(&(d->Value)));
						tTJSVariantClosure clo =
							((tTJSVariant*)(&(d->Value)))->AsObjectClosureNoAddRef();
						clo.AddRef();
						if(clo.Object) vector.push_back(clo.Object);
						if(clo.ObjThis) vector.push_back(clo.ObjThis);
						((tTJSVariant*)(&(d->Value)))->Clear();
					}
				}
				d = nextd;
			}

			if(lv1->SymFlags & TJS_SYMBOL_USING)
			{
				if(((tTJSVariant*)(&(lv1->Value)))->Type() == tvtObject)
				{
					CheckObjectClosureRemove(*(tTJSVariant*)(&(lv1->Value)));
					tTJSVariantClosure clo =
						((tTJSVariant*)(&(lv1->Value)))->AsObjectClosureNoAddRef();
					clo.AddRef();
					if(clo.Object) vector.push_back(clo.Object);
					if(clo.ObjThis) vector.push_back(clo.ObjThis);
					((tTJSVariant*)(&(lv1->Value)))->Clear();
				}
			}
		}

		// delete all members
		lv1 = Symbols;
		lv1lim = lv1 + HashSize;
		for(; lv1 < lv1lim; lv1++)
		{
			tTJSSymbolData * d = lv1->Next;
			while(d)
			{
				tTJSSymbolData * nextd = d->Next;
				if(d->SymFlags & TJS_SYMBOL_USING)
				{
					d->Destory();
				}

				delete d;

				d = nextd;
			}

			if(lv1->SymFlags & TJS_SYMBOL_USING)
			{
				lv1->PostClear();
			}

			lv1->Next = NULL;
		}

		Count = 0;
	}
	catch(...)
	{
		std::vector<iTJSDispatch2*>::iterator i;
		for(i = vector.begin(); i != vector.end(); i++)
		{
			(*i)->Release();
		}

		throw;
	}

	// release all objects
	std::vector<iTJSDispatch2*>::iterator i;
	for(i = vector.begin(); i != vector.end(); i++)
	{
		(*i)->Release();
	}
}
//---------------------------------------------------------------------------
void tTJSCustomObject::_DeleteAllMembers(void)
{
	iTJSDispatch2 * dsps[20];
	tjs_int num_dsps = 0;

	try
	{
		tTJSSymbolData * lv1, *lv1lim;

		// list all members up that hold object
		lv1 = Symbols;
		lv1lim = lv1 + HashSize;
		for(; lv1 < lv1lim; lv1++)
		{
			tTJSSymbolData * d = lv1->Next;
			while(d)
			{
				tTJSSymbolData * nextd = d->Next;
				if(d->SymFlags & TJS_SYMBOL_USING)
				{
					if(((tTJSVariant*)(&(d->Value)))->Type() == tvtObject)
					{
						CheckObjectClosureRemove(*(tTJSVariant*)(&(d->Value)));
						tTJSVariantClosure clo =
							((tTJSVariant*)(&(d->Value)))->AsObjectClosureNoAddRef();
						clo.AddRef();
						if(clo.Object) dsps[num_dsps++] = clo.Object;
						if(clo.ObjThis) dsps[num_dsps++] = clo.ObjThis;
						((tTJSVariant*)(&(d->Value)))->Clear();
					}
				}
				d = nextd;
			}

			if(lv1->SymFlags & TJS_SYMBOL_USING)
			{
				if(((tTJSVariant*)(&(lv1->Value)))->Type() == tvtObject)
				{
					CheckObjectClosureRemove(*(tTJSVariant*)(&(lv1->Value)));
					tTJSVariantClosure clo =
						((tTJSVariant*)(&(lv1->Value)))->AsObjectClosureNoAddRef();
					clo.AddRef();
					if(clo.Object) dsps[num_dsps++] = clo.Object;
					if(clo.ObjThis) dsps[num_dsps++] = clo.ObjThis;
					((tTJSVariant*)(&(lv1->Value)))->Clear();
				}
			}
		}

		// delete all members
		lv1 = Symbols;
		lv1lim = lv1 + HashSize;
		for(; lv1 < lv1lim; lv1++)
		{
			tTJSSymbolData * d = lv1->Next;
			while(d)
			{
				tTJSSymbolData * nextd = d->Next;
				if(d->SymFlags & TJS_SYMBOL_USING)
				{
					d->Destory();
				}

				delete d;

				d = nextd;
			}

			if(lv1->SymFlags & TJS_SYMBOL_USING)
			{
				lv1->PostClear();
			}

			lv1->Next = NULL;
		}

		Count = 0;
	}
	catch(...)
	{
		for(int i = 0; i<num_dsps; i++)
		{
			dsps[i]->Release();
		}
		throw;
	}

	// release all objects
	for(int i = 0; i<num_dsps; i++)
	{
		dsps[i]->Release();
	}

}
//---------------------------------------------------------------------------
tTJSCustomObject::tTJSSymbolData * tTJSCustomObject::Find(const tjs_char * name,
	tjs_uint32 *hint)
{
	// searche an element named "name" and return its "SymbolData".
	// return NULL if the element is not found.

	if(!name) return NULL;

	if(hint && *hint)
	{
		// try finding via hint
		// search over the chain
		tjs_uint32 hash = *hint;
		tjs_int cnt = 0;
		tTJSSymbolData * lv1 = Symbols + (hash & HashMask);
		tTJSSymbolData * prevd = lv1;
		tTJSSymbolData * d = lv1->Next;
		for(; d; prevd = d, d=d->Next, cnt++)
		{
			if(d->Hash == hash && (d->SymFlags & TJS_SYMBOL_USING))
			{
				if(d->NameMatch(name))
				{
					if(cnt>2)
					{
						// move to first
						prevd->Next = d->Next;
						d->Next = lv1->Next;
						lv1->Next = d;
					}
					return d;
				}
			}
		}

		if(lv1->Hash == hash && (lv1->SymFlags & TJS_SYMBOL_USING))
		{
			if(lv1->NameMatch(name))
			{
				return lv1;
			}
		}
	}

	tjs_uint32 hash = tTJSHashFunc<tjs_char *>::Make(name);
	// M80: hint 不能用来缓存“这个名字没找到”。
	// hint 是字符串对象自己的字段，会跨对象共享：
	// 同一个名字在 A 对象上没找到，到 B 对象上就会被当成“不存在”而直接跳过
	// 完整搜索。真包 system.tjs 里 selectFontDoUserSelect 就是这样被吃掉的。
	if(hint) *hint = hash;

	tTJSSymbolData * lv1 = Symbols + (hash & HashMask);

	if(!(lv1->SymFlags & TJS_SYMBOL_USING) && lv1->Next == NULL)
		return NULL; // lv1 is unused and does not have any chains

	// search over the chain
	tjs_int cnt = 0;
	tTJSSymbolData * prevd = lv1;
	tTJSSymbolData * d = lv1->Next;
	for(; d; prevd = d, d=d->Next, cnt++)
	{
		if(d->Hash == hash && (d->SymFlags & TJS_SYMBOL_USING))
		{
			if(d->NameMatch(name))
			{
				if(cnt>2)
				{
					// move to first
					prevd->Next = d->Next;
					d->Next = lv1->Next;
					lv1->Next = d;
				}
				return d;
			}
		}
	}

	if(lv1->Hash == hash && (lv1->SymFlags & TJS_SYMBOL_USING))
	{
		if(lv1->NameMatch(name))
		{
			return lv1;
		}
	}

	return NULL;

}
//---------------------------------------------------------------------------
bool tTJSCustomObject::CallEnumCallbackForData(
	tjs_uint32 flags, tTJSVariant ** params,
	tTJSVariantClosure & callback, iTJSDispatch2 * objthis,
	const tTJSCustomObject::tTJSSymbolData * data)
{
	tjs_uint32 newflags = 0;
	if(data->SymFlags & TJS_SYMBOL_HIDDEN) newflags |= TJS_HIDDENMEMBER;
	if(data->SymFlags & TJS_SYMBOL_STATIC) newflags |= TJS_STATICMEMBER;

	*params[0] = data->Name;
	*params[1] = (tjs_int)newflags;

	if(!(flags & TJS_ENUM_NO_VALUE))
	{
		// get value
		if(TJS_FAILED(TJSDefaultPropGet(flags, *(tTJSVariant*)(&(data->Value)),
			params[2], objthis))) return false;
	}

	tTJSVariant res;
	if(TJS_FAILED(callback.FuncCall(NULL, NULL, NULL, &res,
		(flags & TJS_ENUM_NO_VALUE) ? 2 : 3, params, NULL))) return false;
	return (bool)(tjs_int)(res);
}
//---------------------------------------------------------------------------
void tTJSCustomObject::InternalEnumMembers(tjs_uint32 flags,
	tTJSVariantClosure *callback, iTJSDispatch2 *objthis)
{
	// enumlate members by calling callback.
	// note that member changes(delete or insert) through this function is not guaranteed.
	if(!callback) return;

	tTJSVariant name;
	tTJSVariant newflags;
	tTJSVariant value;
	tTJSVariant * params[3] = { &name, &newflags, &value };

	const tTJSSymbolData * lv1 = Symbols;
	const tTJSSymbolData * lv1lim = lv1 + HashSize;
	for(; lv1 < lv1lim; lv1++)
	{
		const tTJSSymbolData * d = lv1->Next;
		while(d)
		{
			const tTJSSymbolData * nextd = d->Next;

			if(d->SymFlags & TJS_SYMBOL_USING)
			{
				if(!CallEnumCallbackForData(flags, params, *callback, objthis, d)) return ;
			}
			d = nextd;
		}

		if(lv1->SymFlags & TJS_SYMBOL_USING)
		{
			if(!CallEnumCallbackForData(flags, params, *callback, objthis, lv1)) return ;
		}
	}
}
//---------------------------------------------------------------------------
tjs_int tTJSCustomObject::GetValueInteger(const tjs_char * name, tjs_uint32 *hint)
{
	tTJSSymbolData *data = Find(name, hint);
	if(!data) return -1;
	return (tjs_int)data->Value.Integer;
}
//---------------------------------------------------------------------------
tjs_error TJSTryFuncCallViaPropGet(tTJSVariantClosure tvclosure,
	tjs_uint32 flag, tTJSVariant *result,
	tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
{
	// retry using PropGet
	tTJSVariant tmp;
	tvclosure.AddRef();
	tjs_error er;
	try
	{
		er = tvclosure.Object->PropGet(0, NULL, NULL, &tmp,
			TJS_SELECT_OBJTHIS(tvclosure, objthis));
	}
	catch(...)
	{
		tvclosure.Release();
		throw;
	}
	tvclosure.Release();

	if(TJS_SUCCEEDED(er))
	{
		tvclosure = tmp.AsObjectClosure();
		er =
			tvclosure.Object->FuncCall(flag, NULL, NULL, result,
				numparams, param, TJS_SELECT_OBJTHIS(tvclosure, objthis));
		tvclosure.Release();
	}
	return er;
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultFuncCall(tjs_uint32 flag, tTJSVariant &targ, tTJSVariant *result,
	tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
{
	if(targ.Type() == tvtObject)
	{
		tjs_error er = TJS_E_INVALIDTYPE;
		tTJSVariantClosure tvclosure = targ.AsObjectClosure();
		try
		{
			if(tvclosure.Object)
			{
				// bypass
				er =
					tvclosure.Object->FuncCall(flag, NULL, NULL, result,
						numparams, param, TJS_SELECT_OBJTHIS(tvclosure, objthis));
				if(er == TJS_E_INVALIDTYPE)
				{
					// retry using PropGet
					er = TJSTryFuncCallViaPropGet(tvclosure, flag, result,
						numparams, param, objthis);
				}
			}
		}
		catch(...)
		{
			tvclosure.Release();
			throw;
		}
		tvclosure.Release();
		return er;
	}

	return TJS_E_INVALIDTYPE;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::FuncCall(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	tTJSVariant *result, tjs_int numparams, tTJSVariant **param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// this function is called as to call a default method,
		// but this object is not a function.
		return TJS_E_INVALIDTYPE; // so returns TJS_E_INVALIDTYPE
	}

	// M84：TJS2 内置伪成员。真包 Utils.tjs 里 func.setCallMissing(true)
	// 打开「调用缺失成员时转发给 missing 处理器」，我们没实现这个入口，
	// 于是整条 Initialize 链断在这里。
	// M96：TJS2 内置伪成员 obj.getClassNames()，真包 Conductor.tjs 用它。
	if(!TJS_strcmp(membername, TJS_W("getClassNames")))
	{
		iTJSDispatch2 *arr = TJSCreateArrayObject();
		if(arr)
		{
			for(size_t i = 0; i < ClassNames.size(); i++)
			{
				tTJSVariant item(ClassNames[i].c_str());
				arr->PropSetByNum(TJS_MEMBERENSURE, (tjs_int)i, &item, arr);
			}
			if(result)
			{
				tTJSVariantClosure clo(arr, arr);
				*result = clo;
			}
			arr->Release();
		}
		return TJS_S_OK;
	}

	// M105：对象伪方法 foreach(cb)：数组/字典以外的自定义对象也支持
	if(!TJS_strcmp(membername, TJS_W("foreach")) && numparams >= 1)
	{
		tTJSVariantClosure cb = param[0]->AsObjectClosure();
		if(cb.Object)
		{
			tTJSForeachFunction *w = new tTJSForeachFunction(cb);
			tTJSVariantClosure wc(w, NULL);
			EnumMembers(0, &wc, this);
			wc.Release();
		}
		cb.Release();
		if(result) result->Clear();
		return TJS_S_OK;
	}

	if(!TJS_strcmp(membername, TJS_W("setCallMissing")))
	{
		CallMissing = (numparams >= 1 && (tjs_int)*param[0] != 0) ? true : false;
		if(result) result->Clear();
		return TJS_S_OK;
	}

	tTJSSymbolData *data =  Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value_func;
			if(CallGetMissing(membername, value_func))
				return TJSDefaultFuncCall(flag, value_func, result, numparams, param, objthis);
		}

		if(std::getenv("GALBOX_OP_RING") && membername)
		{
			const char *mn = std::getenv("GALBOX_MISS_NAME");
			std::string filt = mn ? mn : "";
			bool want = filt.empty() || std::wstring(membername).find(std::wstring(filt.begin(),filt.end())) != std::wstring::npos;
			if(want)
			{
				std::fprintf(stderr, "   [fnmiss] %ls count=%d ctx=%ls\n",
					(const wchar_t*)membername, (int)Count,
					GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
			}
		}
		// M198：方法体里按名字调用「同级函数」时，TJS2 是用 **this** 去查的。
		// 真包 Override.tjs 把 getInitCallbackFunction 挂在 global 上，而
		// `kag.addHook`/callAfterInit 一类是把 `this` 当 kag 用的 —— 于是
		// 每次查都 MEMBERNOTFOUND，afterInit 注册的几十个标签处理器
		//（syspage quickmenu …）全装不上，标题菜单永远不出按钮。
		// 只在 **自定义对象 + 全局确有同名函数** 时回退到 global 调用。
		{
			extern tTJS *GalBoxEngineExtern();
			static int allow = -1;
			if(allow < 0) allow = std::getenv("GALBOX_GLOBAL_FN_FALLBACK") ? 1 : 0;
			if(allow == 1 && membername)
			{
				tTJS *eng = GalBoxEngineExtern();
				iTJSDispatch2 *glob = eng ? eng->GetGlobalNoAddRef() : NULL;
				if(glob && glob != (iTJSDispatch2 *)this)
				{
					tTJSVariant gv;
					if(TJS_SUCCEEDED(glob->PropGet(0, membername, hint, &gv, glob)) &&
					   gv.Type() == tvtObject)
					{
						if(std::getenv("GALBOX_OP_RING"))
							std::fprintf(stderr, "   [gfn] %ls <- global (ctx=%ls)\n",
								(const wchar_t*)membername,
								GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
						return TJSDefaultFuncCall(flag, gv, result, numparams, param, glob);
					}
				}
			}
		}
		return TJS_E_MEMBERNOTFOUND; // member not found
	}

	// 诊断（GALBOX_VOIDCALL）：成员存在但值是 void，却被当函数调用。
	// 宽松成员读法会把骨架缺口变成 void，真正的断点就藏在这一步之后的
	// 「Cannot convert ((void) to Object)」里 —— 这里把名字打出来。
	if(std::getenv("GALBOX_VOIDCALL") && GetValue(data).Type() == tvtVoid)
	{
		std::fprintf(stderr, "[voidcall] member=%ls ctx=%ls\n",
			(const wchar_t*)(membername ? membername : L"(null)"),
			GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
	}
	return TJSDefaultFuncCall(flag, GetValue(data), result, numparams, param, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultPropGet(tjs_uint32 flag, tTJSVariant &targ, tTJSVariant *result,
	iTJSDispatch2 *objthis)
{
	if(!(flag & TJS_IGNOREPROP))
	{
		// if TJS_IGNOREPROP is not specified

		// if member's type is tvtObject, call the object's PropGet with "member=NULL"
		//  ( default member invocation ). if it is succeeded, return its return value.
		// if the PropGet's return value is TJS_E_ACCESSDENYED,
		// return as an error, otherwise return the member itself.
		if(targ.Type() == tvtObject)
		{
			tTJSVariantClosure tvclosure = targ.AsObjectClosure();
			tjs_error hr = TJS_E_NOTIMPL;
			try
			{
				if(tvclosure.Object)
				{
					hr = tvclosure.Object->PropGet(0, NULL, NULL, result,
						TJS_SELECT_OBJTHIS(tvclosure, objthis));
				}
			}
			catch(...)
			{
				tvclosure.Release();
				throw;
			}
			tvclosure.Release();
			if(TJS_SUCCEEDED(hr)) return hr;
			if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
				hr != TJS_E_INVALIDOBJECT)
				return hr;
		}
	}

	// return the member itself
	if(!result) return TJS_E_INVALIDPARAM;

	result->CopyRef(targ);

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::PropGet(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	tTJSVariant *result,
	iTJSDispatch2 *objthis)
{
	// 诊断：记住最近一次属性读的名字，getter 里抛错时才说得出是谁。
	GalBoxLastPropName = membername;
	if(RebuildHashMagic != TJSGlobalRebuildHashMagic)
	{
		RebuildHash();
	}


	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// this object itself has no information on PropGet with membername == NULL
		return TJS_E_INVALIDTYPE;
	}


	// M232：`_thisClass` —— 类方法的静态上下文（类对象/构造函数上下文）。
	// 真包 uipsdinfo.uiPsdKeyword.normalize 用它缓存 _convHash/_regExp。
	if(!TJS_strcmp(membername, TJS_W("_thisClass")))
	{
		if(std::getenv("GALBOX_THISCLASS_DBG"))
		{
			tTJSVariant lv;
			tjs_error lhr = GalBoxThisClassObj
				? GalBoxThisClassObj->PropGet(0, TJS_W("length"), NULL, &lv, GalBoxThisClassObj)
				: TJS_E_FAIL;
			std::fprintf(stderr, "[thisclass-hit] obj=%p (%s) len_hr=%d len_t=%d",
				(void*)GalBoxThisClassObj, GalBoxThisClassObj ? "set" : "NULL",
				(int)lhr, GalBoxThisClassObj ? (int)lv.Type() : -1);
			if(GalBoxThisClassObj && lv.Type() == tvtInteger)
				std::fprintf(stderr, " len=%d", (int)lv.AsInteger());
			std::fprintf(stderr, "\n");
		}
		if(GalBoxThisClassObj)
		{
			if(result) result->SetObject(GalBoxThisClassObj, GalBoxThisClassObj);
			return TJS_S_OK;
		}
	}

	// M84：setCallMissing 按属性取，返回可调用的原生函数（ObjThis 绑自己）。
	if(!TJS_strcmp(membername, TJS_W("setCallMissing")))
	{
		if(result)
		{
			tTJSVariantClosure clo(GetSetCallMissingFunction(), this);
			*result = clo;
		}
		return TJS_S_OK;
	}

	extern const tjs_char *GalBoxCurCtx;   // 定义在 tjsInterCodeExec.cpp（TJS 命名空间内）
	// M128 诊断（GALBOX_PROBE_NAMES=1）：谁在读 `.names`？
	// `EventProxyLayer: レイヤ xxxがありません` 只在 `owner.names[tag]` 取不到时抛，
	// 但 owner 是哪个对象、names 是哪一份字典，光看字节码看不出来。
	static const bool s_probeNames = getenv("GALBOX_PROBE_NAMES") != NULL;
	if(s_probeNames && membername && !TJS_strcmp(membername, TJS_W("names")))
	{
		char cn[128]; int k = 0;
		const tjs_char *ctx = TJS::GalBoxCurCtx;
		if(ctx) for(const tjs_char *q = ctx; *q && k < 120; ++q) cn[k++] = (*q < 128) ? (char)*q : '?';
		cn[k] = 0;
		tTJSSymbolData *dg = Find(membername, hint);
		std::fprintf(stderr, "[names] obj=%p ctx=%s has=%d stub=%d cls=%d vtype=%d msgL=%d dlgL=%d\n",
			(void *)this, cn[0] ? cn : "?", dg ? 1 : 0,
			Find(TJS_W("isUiStub"), NULL) ? 1 : 0, 0,
			dg ? (int)((const tTJSVariant *)&dg->Value)->Type() : -9,
			Find(TJS_W("marginRCh"), NULL) ? 1 : 0,
			Find(TJS_W("isDialogLayer"), NULL) ? 1 : 0);
		if(s_probeNames && cn && strcmp(cn, "EventProxyLayer") == 0) {
			for(size_t ci = 0; ci < ClassNames.size() && ci < 6; ++ci) {
				const unsigned char *raw = (const unsigned char *)ClassNames[ci].c_str();
				std::fprintf(stderr, "[names]   class[%zu] hex=", ci);
				for(int bi = 0; bi < 40 && raw[bi]; ++bi) std::fprintf(stderr, "%02x", raw[bi]);
				std::fprintf(stderr, "\n");
			}
		}
	}
	tTJSSymbolData * data = Find(membername, hint);
	// GalBox：KAGEX 的 UI 注册表兜底。
	//
	// `EventProxyLayer` 的字节码只有一句：`this.target = owner.names[tag];`
	// `if (this.target === void) throw "レイヤ <tag>がありません"`。owner 是游戏
	// 自己的图层实例，它的 `names` 是类里 `new Dictionary()` 出来的**原生字典**，
	// 所以脚本侧的 property getter 拦不住（子类 `var names` 直接遮蔽）——
	// 只能在这个属性读点补：只要是 EventProxyLayer 在读 names，且那份字典
	// 还没有 game 需要的层，就调 TJS 侧的 `__gbFillNames` 把替身层塞进去。
	//
	// 命中面很窄（上下文名 + 成员名 + 对象类型），对本就正常的图层没有任何影响。
	if(membername && data && !TJS_strcmp(membername, TJS_W("names")))
	{
		static const bool s_uiDisabled = getenv("GALBOX_UI_STUB") != NULL &&
			std::string(getenv("GALBOX_UI_STUB")) == "0";
		if(!s_uiDisabled)
		{
			const tjs_char *ctx = TJS::GalBoxCurCtx;
			if(ctx && !TJS_strcmp(ctx, TJS_W("EventProxyLayer")))
			{
				tTJSVariant &mv = *(tTJSVariant *)&data->Value;
				if(mv.Type() == tvtObject)
				{
					extern tTJS *GalBoxEngineExtern();
					tTJS *eng = GalBoxEngineExtern();
					iTJSDispatch2 *global = eng ? eng->GetGlobalNoAddRef() : NULL;
					if(global)
					{
						tTJSVariant fn;
						if(TJS_SUCCEEDED(global->PropGet(0, TJS_W("__gbUiAdoptNames"), NULL, &fn, global)) &&
							fn.Type() == tvtObject)
						{
							tTJSVariantClosure clo = fn.AsObjectClosureNoAddRef();
							tTJSVariant selfVar((iTJSDispatch2 *)this);
							tTJSVariant *args[1] = { &selfVar };
							tTJSVariant ret;
							clo.FuncCall(0, NULL, NULL, &ret, 1, args, global);
						}
					}
				}
			}
		}
	}

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value;
			if(CallGetMissing(membername, value))
				return TJSDefaultPropGet(flag, value, result, objthis);
		}
	}

	// M99：TJS2 允许通过实例/类对象直接拿到某个全局类（真包 Voice.tjs 的
	// `super.WaveSoundBuffer` 就是这种写法）。ClassNames 里只有实例自己的类名，
	// 拿不到基类，所以这里放宽成「名字能解析到一个全局 Class 对象就返回它」。
	static bool inResolve = false;   // 钩子会回头查 global，必须防重入
	if(!data && membername && GalBoxClassResolveHook && !inResolve)
	{
		inResolve = true;
		tTJSVariant tmp;
		bool resolved = GalBoxClassResolveHook(membername, &tmp);
		inResolve = false;
		if(resolved && tmp.Type() == tvtObject)
		{
			tTJSVariantClosure tc = tmp.AsObjectClosureNoAddRef();
			const bool anyObj = std::getenv("GALBOX_CLASS_RESOLVE_ANY") != NULL;
			if(tc.Object && (anyObj ||
			   tc.Object->IsInstanceOf(0, NULL, NULL, TJS_W("Class"),
			                                         tc.ObjThis ? tc.ObjThis : tc.Object) == TJS_S_TRUE))
			{
				if(std::getenv("GALBOX_OP_RING"))
					std::fprintf(stderr, "[cls] instance->class %ls\n",
					             membername ? (const wchar_t*)membername : L"(default)");
				if(result) *result = tmp;
				return TJS_S_OK;
			}
		}
	}

	// M129f：membername 为 NULL 表示「取默认成员」（`obj.()`），原版此处
	// 一定要先判 membername 再 Add —— 少了这个判空，TJS_MEMBERENSURE 的
	// 默认成员取用会在 Add(NULL) 里炸掉（真包 + OP_RING 复现 SIGSEGV）。
	if(!data && (flag & TJS_MEMBERENSURE) && membername)
	{
		// create a member when TJS_MEMBERENSURE is specified
		data = Add(membername, hint);
	}

	if(!data) {
		static const bool dbgMiss = std::getenv("GALBOX_OP_RING") != nullptr;
		const char *missName = std::getenv("GALBOX_MISS_NAME");
		static const std::wstring missFilter =
			missName ? std::wstring(missName, missName + strlen(missName)) : std::wstring();
		bool wantMiss = false;
		if(dbgMiss && membername)
		{
			if(missFilter.empty())
				wantMiss = TJS_strstr(membername, TJS_W("selectFont")) != NULL;
			else
				wantMiss = std::wstring(membername).find(missFilter) != std::wstring::npos;
		}
		if(wantMiss)
		{
			bool isCls = (IsInstanceOf(0, NULL, NULL, TJS_W("Class"), this) == TJS_S_TRUE);
			// 对象自己有没有 name 成员 —— 这块探针在 M129f 里被删成常量：
			// tvtString 变体可能是 String==NULL 的空字符串，GetString()/
			// operator const tjs_char* 会直接解空（真包 + OP_RING 实测
			// SIGSEGV，正好落在这段探针里）。名字对定位没帮助，砍掉。
			const tjs_char *selfName = TJS_W("-");
			// M129：顺带打一条上下文栈。真包报错的 ctx 常常是「谁在调用」，
			// 而不是「谁在读」—— 只有栈才能把它们区分开。
			{
				const tjs_char **r = GalBoxCtxRingExtern();
				std::fputs("[stack]", stderr);
				for(int i = 0; i < 24 && r && r[i]; ++i)
					std::fprintf(stderr, " %d:%ls", i, (const wchar_t*)r[i]);
				std::fputc('\n', stderr);
			}
			// M129：这个对象到底是谁 —— 打几个「如果有就说明身份」的成员名。
			{
				static const tjs_char *probeKeys[] = {
					TJS_W("tagname"), TJS_W("target"), TJS_W("exp"), TJS_W("storage"),
					TJS_W("elm"), TJS_W("objects"), TJS_W("messages"), TJS_W("player"),
					TJS_W("conductor"), TJS_W("afterstory"), NULL };
				std::fputs("[objhas]", stderr);
				for(int i = 0; probeKeys[i]; ++i)
					if(Find(probeKeys[i], NULL))
						std::fprintf(stderr, " %ls", (const wchar_t*)probeKeys[i]);
				std::fputc('\n', stderr);
			}
			// M129f：对象身份探针。**不要**去遍历 Symbols 取名字 —— 真包里
			// 有些 tTJSSymbolData 的 Name 指针是悬空的（删过的成员），
			// `GetName()` 里 `*Name` 直接 SIGSEGV（OP_RING 实测）。改成
			// 「几个身份标志成员在不在」，安全且够用。
			{
				static const tjs_char *idKeys[] = {
					TJS_W("Plugins"), TJS_W("VK_NUMPAD8"), TJS_W("tf"), TJS_W("kag"),
					TJS_W("Scripts"), TJS_W("System"), TJS_W("uibase"), NULL };
				std::fputs("[objid]", stderr);
				for(int i = 0; idKeys[i]; ++i)
					if(Find(idKeys[i], NULL))
						std::fprintf(stderr, " %ls", (const wchar_t*)idKeys[i]);
				std::fputc('\n', stderr);
			}
			std::fprintf(stderr, "[obj] miss %ls self=%ls clsnames=%d count=%d isClass=%d name0=%ls\n",
			             (const wchar_t*)membername,
			             (const wchar_t*)selfName, (int)ClassNames.size(),
			             (int)Count, isCls ? 1 : 0,
			             ClassNames.size() ? (const wchar_t*)ClassNames[0].c_str() : TJS_W("-"));
		}
		// M129：**普通对象**（不是 class 实例）读不存在的成员 = void，不是错误。
		// TJS2 的语义分两种：class 实例上缺成员才抛
		//     Member "x" does not exist
		//（负向对照夹具靠这条），而 `new Object()` / 字典 / 匿名对象上读不到就是
		// void。我们之前一律抛，真包 KAGEX 的 getCommandTarget 里
		//     if(elm.class == void) ...
		// （`class` 只是标签上的一个可选属性名）直接抛成致命错误，
		// 整个 [next] 分流断在 scenario/start.ks:9。
		// ⚠️ 只放开 `class` 这一个名字（真包用它的地方是「标签上的可选属性」）。
		// 全量放开会让真包在启动后进入死循环（M129 实测 900s 超时），先窄修。
		// ⚠️ 默认关（GALBOX_TAGLENIENT=1 开）。开了能越过 start.ks:9 的
		// `elm.class`，但随后 KAGEX 的配置注入会让一个 getter 自递归
		//（MusicTitleAutoHideTime），整局卡死 —— 那条线还没修完，先不放到
		// 默认路径上。
		// 判定条件收紧到「这就是一个**标签元素**」：KAG 的 elm 一定有 tagname，
		// 而标签上的属性（class / init / cond / …）在原版里都是可缺的字典键。
		// 之前按「调用链里有 getCommandTarget」判定太宽，连普通对象读不到的
		// 成员也变 void，真包随即陷入死循环（1.9M 次 getter + 反复 eval）。
		// M129d：**我们自己的标签元素**（__scTag 造的那个字典）读不到成员 = void。
		// 原版 KAG 的 elm 是「只带本次标签写了的属性」的字典，`elm.class`
		// 这种可选属性缺席是常态；我们的对象是普通对象，读不到就抛 ——
		// 后果不只是那条标签死，而是**报错流程自己先炸**：
		// KAGEX 的致命对话框拿 elm 去取对象信息（getEnvObject 读 elm.class），
		// 于是屏幕上显示的错误变成 `Member "class" does not exist`，
		// 真实错误被彻底盖住（和 M129 的 callStackDepth / curLineStr 同型）。
		// 判定只认我们打的标记 `__gbElm`，不碰任何游戏侧对象，绝无放大风险。
		// M129f：默认生效（原先是二分定位用的 GALBOX_ELM_LENIENT 门控）。
		// 依据是 LineMode.onTagExtract 里对 elm 的**布尔/字符串属性读取**：
		// `elm.delayrun`、`elm.class`、`elm.cond` 在 KAGEX 里都是「有就读、没有就当 void」
		// 的可选属性，原版 parser 会预置成 void；我们造的 elm 只有本次标签写了
		// 的那几个键，缺一个就抛 Member does not exist，而这条抛发生在线模式
		// 分词的最内层 —— 结果就是正文一个字都排不出去（真包 textOps=0）。
		if(membername && !(flag & TJS_MEMBERMUSTEXIST) &&
		   Find(TJS_W("__gbElm"), NULL) != NULL)
		{
			if(result) result->Clear();
			return TJS_S_OK;
		}
		// M129f：`delayrun` 是 KAG 的**标签属性名**，不是真正的对象成员。
		// 真包 KAGEX 的 onTagExtract 会读一个没传进来的第 4 个实参上的
		// `delayrun`（`%-5.delayrun`），那一格在我们 VM 里是调用方栈的残留，
		// 实测正好是 global 对象 ⇒ 抛 `Member "delayrun" does not exist` ⇒
		// 整段剧本的标签分发在第二条 tag 上死掉（屏幕上「致命的なエラー」）。
		// 这个属性在任何对象上都只可能是「有就读、没有就是 void」的语义，
		// 所以按名放行，不放宽其他任何成员。
		// 白名单：KAG/KAGEX 的**标签可选属性**。这些名字在剧本里永远写作
		// `[tag attr=...]`，语义是「有就读、没有当 void」；真正的对象成员表
		// 里没有它们。真包里的读取方（LineModeEx.onTagExtract 一边）会去读
		// 一个**没传进来的实参**上的这些属性，我们 VM 那一格是调用方栈残留
		//（实测 delayrun 那次正好是 global 对象），于是抛
		// `Member "x" does not exist` —— 每撞一个就断一段剧本的分发。
		// 只放行这一份名单，别的成员照旧严格。
		static const tjs_char *kTagAttrNames[] = {
			TJS_W("delayrun"), TJS_W("notext"), TJS_W("cond"), TJS_W("class"),
			TJS_W("canskip"), TJS_W("clickstr"), TJS_W("clickpos"),
			TJS_W("nowait"), TJS_W("autocr"),
			// LineModeEx.onTagExtract 里成组出现的几个（`[same] [r] [language]
			// [case]` 是 KAG 的行内排版标签，不带属性时也要能读成 void）。
			TJS_W("same"), TJS_W("language"), TJS_W("case"),
			// 行首行尾的换行/清除类标签名。
			TJS_W("noerase"), TJS_W("erase"), TJS_W("r"),
			// UILoader / uipsd 解析时把「元素」当标签属性袋用：
			// `elm.storage`（外部 .func 里写的 storage=...）缺了就是 void。
			TJS_W("storage"), TJS_W("target"), NULL };
		bool isTagAttr = false;
		if(membername)
			for(int i = 0; kTagAttrNames[i]; ++i)
				if(TJS_strcmp(membername, kTagAttrNames[i]) == 0) { isTagAttr = true; break; }

		// M214：类名叫 Dictionary 的对象（KAGEX 里 `new Dictionary()` 的实例，
		// 以及被包装成 Dictionary 的配置袋）读不到成员时**必须**是 void ——
		// 真包 MainWindow.createMenuFromList 就是 `el.storage` 这种读法，
		// 空字典上抛 MEMBERNOTFOUND 会把整个菜单构建打断。
		{
			bool dictLike = false;
			for(size_t ci = 0; ci < ClassNames.size(); ++ci)
			{
				if(!TJS_strcmp(ClassNames[ci].c_str(), TJS_W("Dictionary"))) { dictLike = true; break; }
			}
			if(dictLike && !(flag & TJS_MEMBERMUSTEXIST))
			{
				if(result) result->Clear();
				return TJS_S_OK;
			}
		}
		if(isTagAttr && !(flag & TJS_MEMBERMUSTEXIST))
		{
			if(result) result->Clear();
			return TJS_S_OK;
		}
		if(membername && std::getenv("GALBOX_TAGLENIENT") &&
		   !(flag & TJS_MEMBERMUSTEXIST) && ClassNames.size() == 0 &&
		   Find(TJS_W("tagname"), NULL) != NULL &&
		   IsInstanceOf(0, NULL, NULL, TJS_W("Class"), this) != TJS_S_TRUE)
		{
			if(result) result->Clear();
			return TJS_S_OK;
		}
		// M209（自验开关 GALBOX_MISS_VOID=1）：把「class 实例上读不到成员」
		// 一律当 void。TJS2 的脚本语义是 JS 式（读不到就是 void），真包
		// KAGEX 大量 `if (r.black !== void)` 依赖这条；我们这里抛
		// MEMBERNOTFOUND 直接把 react.tjs 的 after-init 链打死。
		static const bool s_missVoid = std::getenv("GALBOX_MISS_VOID") != nullptr;
		if(s_missVoid && membername && !(flag & TJS_MEMBERMUSTEXIST))
		{
			if(result) result->Clear();
			return TJS_S_OK;
		}
		return TJS_E_MEMBERNOTFOUND; // not found
	}

	return TJSDefaultPropGet(flag, GetValue(data), result, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultPropSet(tjs_uint32 flag, tTJSVariant &targ, const tTJSVariant *param,
	iTJSDispatch2 *objthis)
{
	if(!(flag & TJS_IGNOREPROP))
	{
		if(targ.Type() == tvtObject)
		{
			// roughly the same as TJSDefaultPropGet
			tTJSVariantClosure tvclosure = targ.AsObjectClosure();
			tjs_error hr = TJS_E_NOTIMPL;
			try
			{
				if(tvclosure.Object)
				{
					hr = tvclosure.Object->PropSet(0, NULL, NULL, param,
						TJS_SELECT_OBJTHIS(tvclosure, objthis));
				}
			}
			catch(...)
			{
				tvclosure.Release();
				throw;
			}
			tvclosure.Release();
			if(TJS_SUCCEEDED(hr)) return hr;
			if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
				hr != TJS_E_INVALIDOBJECT)
				return hr;
		}
	}

	// normal substitution
	if(!param) return TJS_E_INVALIDPARAM;

	targ.CopyRef(*param);

	return TJS_S_OK;

}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::PropSet(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	const tTJSVariant *param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// no action is defined with the default member
		return TJS_E_INVALIDTYPE;
	}

	static const bool s_probeNames = getenv("GALBOX_PROBE_NAMES") != NULL;
	if(s_probeNames && membername && !TJS_strcmp(membername, TJS_W("names")))
	{
		extern const tjs_char *GalBoxCurCtx;
		char cn[128]; int k = 0;
		const tjs_char *ctx = TJS::GalBoxCurCtx;
		if(ctx) for(const tjs_char *q = ctx; *q && k < 120; ++q) cn[k++] = (*q < 128) ? (char)*q : '?';
		cn[k] = 0;
		std::fprintf(stderr, "[names-set] obj=%p ctx=%s existing=%d\n",
			(void *)this, cn[0] ? cn : "?", Find(membername, hint) ? 1 : 0);
	}
	tTJSSymbolData * data;
	if(CallMissing)
	{
		data = Find(membername, hint);
		if(!data)
		{
			// call 'missing' method
			if(CallSetMissing(membername, *param))
				return TJS_S_OK;
		}
	}

	if(flag & TJS_MEMBERENSURE)
		data = Add(membername, hint); // create a member when TJS_MEMBERENSURE is specified
	else
		data = Find(membername, hint);

	if(!data) {
		// M113（兼容模式）：给不存在的成员赋值一律当 no-op。真包
		// LogWindow.tjs 的 `borderStyle = bsNone` 落在类/实例对象上，
		// 我们骨架没这个字段，严格返回 MEMBERNOTFOUND 会让 VM 的
		// SetProperty* 抛异常，把 dragutil / main/custom 整条链打断。
		// M129f：**类对象**上的赋值不能丢。TJS2 里 `Class.member = x` 是
		// 静态成员（KAGEX 的 `LineModeEx.waitTags = %[...]` 就是），
		// M113 的「一律 no-op」会把它吃掉，随后 `this.LineModeEx.waitTags`
		// 读不到 → `Member "waitTags" does not exist` → LineMode 的
		// onTagExtract 在分词阶段就抛，正文一个字都进不了队列
		// （真包 textOps=0 的直接原因）。只对类对象放行，实例/图层对象
		// 仍按 M113 的 no-op（那里的宽松是为了吞骨架缺口，有实测依据）。
		if(GalBoxLenientClassPropGet) {
			bool clsObj = membername &&
				IsInstanceOf(0, NULL, NULL, TJS_W("Class"), this) == TJS_S_TRUE;
			if(clsObj) {
				data = Add(membername, hint);
				if(std::getenv("GALBOX_OP_RING"))
					std::fprintf(stderr, "[objset] %ls (class-static)\n",
					             (const wchar_t*)membername);
			} else {
				if(std::getenv("GALBOX_OP_RING"))
					std::fprintf(stderr, "[objset] %ls\n",
					             membername ? (const wchar_t*)membername : L"(null)");
				return TJS_S_OK;
			}
		} else
			return TJS_E_MEMBERNOTFOUND; // not found
	}

	if(flag & TJS_HIDDENMEMBER)
		data->SymFlags |= TJS_SYMBOL_HIDDEN;
	else
		data->SymFlags &= ~TJS_SYMBOL_HIDDEN;

	if(flag & TJS_STATICMEMBER)
		data->SymFlags |= TJS_SYMBOL_STATIC;
	else
		data->SymFlags &= ~TJS_SYMBOL_STATIC;

	//-- below is mainly the same as TJSDefaultPropSet

	if(!(flag & TJS_IGNOREPROP))
	{
		if(GetValue(data).Type() == tvtObject)
		{
			tTJSVariantClosure tvclosure =
				GetValue(data).AsObjectClosureNoAddRef();
			if(tvclosure.Object)
			{
				// M127e：setter 重入判死（见文件开头 GalBoxPropSetGuard）
				int rec = GalBoxPropSetGuard::Enter((void *)this, membername);
				if(rec < 0)
					TJS_eTJSError(TJS_W("property setter recursion (same member set from its own setter)"));
				tjs_error hr;
				try {
					hr = tvclosure.Object->PropSet(0, NULL, NULL, param,
						TJS_SELECT_OBJTHIS(tvclosure, objthis));
				} catch(...) {
					GalBoxPropSetGuard::Leave(rec);
					throw;
				}
				GalBoxPropSetGuard::Leave(rec);
				if(TJS_SUCCEEDED(hr)) return hr;
				if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
					hr != TJS_E_INVALIDOBJECT)
					return hr;
			}
			data = Find(membername, hint);
		}
	}


	if(!param) return TJS_E_INVALIDPARAM;

	CheckObjectClosureRemove(GetValue(data));
	try
	{
		GetValue(data).CopyRef(*param);
	}
	catch(...)
	{
		CheckObjectClosureAdd(GetValue(data));
		throw;
	}
	CheckObjectClosureAdd(GetValue(data));

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::GetCount(tjs_int *result, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(!result) return TJS_E_INVALIDPARAM;

	*result = Count;

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::PropSetByVS(tjs_uint32 flag, tTJSVariantString *membername,
	const tTJSVariant *param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// no action is defined with the default member
		return TJS_E_INVALIDTYPE;
	}

	tTJSSymbolData * data;
	if(CallMissing)
	{
		data = Find((const tjs_char *)(*membername), membername->GetHint());
		if(!data)
		{
			// call 'missing' method
			if(CallSetMissing((const tjs_char *)(*membername), *param))
				return TJS_S_OK;
		}
	}

	if(flag & TJS_MEMBERENSURE)
		data = Add(membername); // create a member when TJS_MEMBERENSURE is specified
	else
		data = Find((const tjs_char *)(*membername), membername->GetHint());

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	if(flag & TJS_HIDDENMEMBER)
		data->SymFlags |= TJS_SYMBOL_HIDDEN;
	else
		data->SymFlags &= ~TJS_SYMBOL_HIDDEN;

	if(flag & TJS_STATICMEMBER)
		data->SymFlags |= TJS_SYMBOL_STATIC;
	else
		data->SymFlags &= ~TJS_SYMBOL_STATIC;

	//-- below is mainly the same as TJSDefaultPropSet

	if(!(flag & TJS_IGNOREPROP))
	{
		if(GetValue(data).Type() == tvtObject)
		{
			tTJSVariantClosure tvclosure =
				GetValue(data).AsObjectClosureNoAddRef();
			if(tvclosure.Object)
			{
				// M127e：setter 重入判死（见文件开头 GalBoxPropSetGuard）
				int rec = GalBoxPropSetGuard::Enter((void *)this,
					(const tjs_char *)(*membername));
				if(rec < 0)
					TJS_eTJSError(TJS_W("property setter recursion (same member set from its own setter)"));
				tjs_error hr;
				try {
					hr = tvclosure.Object->PropSet(0, NULL, NULL, param,
						TJS_SELECT_OBJTHIS(tvclosure, objthis));
				} catch(...) {
					GalBoxPropSetGuard::Leave(rec);
					throw;
				}
				GalBoxPropSetGuard::Leave(rec);
				if(TJS_SUCCEEDED(hr)) return hr;
				if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
					hr != TJS_E_INVALIDOBJECT)
					return hr;
			}
			data = Find((const tjs_char *)(*membername), membername->GetHint());
		}
	}


	if(!param) return TJS_E_INVALIDPARAM;

	CheckObjectClosureRemove(GetValue(data));
	try
	{
		GetValue(data).CopyRef(*param);
	}
	catch(...)
	{
		CheckObjectClosureAdd(GetValue(data));
		throw;
	}
	CheckObjectClosureAdd(GetValue(data));

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::EnumMembers(tjs_uint32 flag, tTJSVariantClosure *callback, iTJSDispatch2 *objthis)
{
	if(!GetValidity()) return TJS_E_INVALIDOBJECT;

	InternalEnumMembers(flag, callback, objthis);

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::DeleteMember(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		return TJS_E_MEMBERNOTFOUND;
	}

	if(!DeleteByName(membername, hint)) return TJS_E_MEMBERNOTFOUND;

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultInvalidate(tjs_uint32 flag, tTJSVariant &targ, iTJSDispatch2 *objthis)
{

	if(targ.Type() == tvtObject)
	{
		tTJSVariantClosure tvclosure = targ.AsObjectClosureNoAddRef();
		if(tvclosure.Object)
		{
			// bypass
			return
				tvclosure.Object->Invalidate(flag, NULL, NULL,
					TJS_SELECT_OBJTHIS(tvclosure, objthis));
		}
	}

	return TJS_S_FALSE;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::Invalidate(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		if(IsInvalidated) return TJS_S_FALSE;
		_Finalize();
		return TJS_S_TRUE;
	}

	tTJSSymbolData * data = Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value;
			if(CallGetMissing(membername, value))
				return TJSDefaultInvalidate(flag, value, objthis);
		}
	}

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	return TJSDefaultInvalidate(flag, GetValue(data), objthis);
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultIsValid(tjs_uint32 flag, tTJSVariant &targ, iTJSDispatch2 * objthis)
{
	if(targ.Type() == tvtObject)
	{
		tTJSVariantClosure tvclosure =targ.AsObjectClosureNoAddRef();
		if(tvclosure.Object)
		{
			// bypass
			return
				tvclosure.Object->IsValid(flag, NULL, NULL,
					TJS_SELECT_OBJTHIS(tvclosure, objthis));
		}
	}

	// the target type is not tvtObject
	return TJS_S_TRUE;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::IsValid(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	iTJSDispatch2 *objthis)
{
	if(membername == NULL)
	{
		if(IsInvalidated) return TJS_S_FALSE;
		return TJS_S_TRUE;
	}

	tTJSSymbolData * data = Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value;
			if(CallGetMissing(membername, value))
				return TJSDefaultIsValid(flag, value, objthis);
		}
	}

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	return TJSDefaultIsValid(flag, GetValue(data), objthis);
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultCreateNew(tjs_uint32 flag, tTJSVariant &targ,
	iTJSDispatch2 **result, tjs_int numparams, tTJSVariant **param,
	iTJSDispatch2 *objthis)
{
	if(targ.Type() == tvtObject)
	{
		tTJSVariantClosure tvclosure = targ.AsObjectClosureNoAddRef();
		if(tvclosure.Object)
		{
			// bypass
			return
				tvclosure.Object->CreateNew(flag, NULL, NULL, result, numparams,
					param, TJS_SELECT_OBJTHIS(tvclosure, objthis));
		}
	}

	return TJS_E_INVALIDTYPE;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::CreateNew(tjs_uint32 flag, const tjs_char * membername, tjs_uint32 *hint,
	iTJSDispatch2 **result, tjs_int numparams, tTJSVariant **param,
	iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// as an action of the default member, this object cannot create an object
		// because this object is not a class
		return TJS_E_INVALIDTYPE;
	}

	tTJSSymbolData * data = Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value;
			if(CallGetMissing(membername, value))
				return TJSDefaultCreateNew(flag, value, result, numparams, param, objthis);
		}
	}

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	return TJSDefaultCreateNew(flag, GetValue(data), result, numparams, param, objthis);
}
//---------------------------------------------------------------------------
/*
tjs_error TJS_INTF_METHOD
tTJSCustomObject::GetSuperClass(tjs_uint32 flag, iTJSDispatch2 **result,
		iTJSDispatch2 *objthis)
{
	// TODO: GetSuperClass's reason for being
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	return TJS_E_NOTIMPL;
}
*/
//---------------------------------------------------------------------------
tjs_error TJSDefaultIsInstanceOf(tjs_uint32 flag, tTJSVariant &targ, const tjs_char *name,
	iTJSDispatch2 *objthis)
{
	tTJSVariantType vt;
	vt = targ.Type();
	if(vt == tvtVoid)
	{
		return TJS_S_FALSE;
	}

	if(!TJS_strcmp(name, TJS_W("Object"))) return TJS_S_TRUE;


	switch(vt)
	{
	case tvtVoid:
		return TJS_S_FALSE; // returns always false about tvtVoid
	case tvtInteger:
	case tvtReal:
		if(!TJS_strcmp(name, TJS_W("Number"))) return TJS_S_TRUE;
		return TJS_S_FALSE;
	case tvtString:
		if(!TJS_strcmp(name, TJS_W("String"))) return TJS_S_TRUE;
		return TJS_S_FALSE;
	case tvtOctet:
		if(!TJS_strcmp(name, TJS_W("Octet"))) return TJS_S_TRUE;
		return TJS_S_FALSE;
	case tvtObject:
		if(vt == tvtObject)
		{
			tTJSVariantClosure tvclosure =targ.AsObjectClosureNoAddRef();
			if(tvclosure.Object)
			{
				// bypass
				return
					tvclosure.Object->IsInstanceOf(flag, NULL, NULL, name,
						TJS_SELECT_OBJTHIS(tvclosure, objthis));
			}
			return TJS_S_FALSE;
		}
	}

	return TJS_S_FALSE;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::IsInstanceOf(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	const tjs_char *classname, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	if(membername == NULL)
	{
		// always returns true if "Object" is specified
		if(!TJS_strcmp(classname, TJS_W("Object")))
		{
			return TJS_S_TRUE;
		}

		// look for the class instance information
		for(tjs_uint i=0; i<ClassNames.size(); i++)
		{
			if(!TJS_strcmp(ClassNames[i].c_str(), classname))
			{
				return TJS_S_TRUE;
			}
		}

		return TJS_S_FALSE;
	}

	tTJSSymbolData * data = Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call 'missing' method
			tTJSVariant value;
			if(CallGetMissing(membername, value))
				return TJSDefaultIsInstanceOf(flag, value, classname, objthis);
		}
	}

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	return TJSDefaultIsInstanceOf(flag, GetValue(data), classname, objthis);
}
//---------------------------------------------------------------------------
tjs_error TJSDefaultOperation(tjs_uint32 flag, tTJSVariant &targ,
	tTJSVariant *result, const tTJSVariant *param, iTJSDispatch2 *objthis)
{
	tjs_uint32 op = flag & TJS_OP_MASK;

	if(op!=TJS_OP_INC && op!=TJS_OP_DEC && param == NULL)
		return TJS_E_INVALIDPARAM;

	if(op<TJS_OP_MIN || op>TJS_OP_MAX)
		return TJS_E_INVALIDPARAM;

	if(targ.Type() == tvtObject)
	{
		// the member may be a property handler if the member's type is "tvtObject"
		// so here try to access the object.
		tjs_error hr;

		tTJSVariantClosure tvclosure;
		tvclosure = targ.AsObjectClosureNoAddRef();
		if(tvclosure.Object)
		{
			iTJSDispatch2 * ot = TJS_SELECT_OBJTHIS(tvclosure, objthis);

			tTJSVariant tmp;
			hr = tvclosure.Object->PropGet(0, NULL, NULL, &tmp, ot);
			if(TJS_SUCCEEDED(hr))
			{
				TJSDoVariantOperation(op, tmp, param);

				hr = tvclosure.Object->PropSet(0, NULL, NULL, &tmp, ot);
				if(TJS_FAILED(hr)) return hr;

				if(result) result->CopyRef(tmp);

				return TJS_S_OK;
			}
			else if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
				hr != TJS_E_INVALIDOBJECT)
			{
				return hr;
			}

			// normal operation is proceeded if "PropGet" is failed.
		}
	}

	TJSDoVariantOperation(op, targ, param);

	if(result) result->CopyRef(targ);

	return TJS_S_OK;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::Operation(tjs_uint32 flag, const tjs_char *membername, tjs_uint32 *hint,
	tTJSVariant *result, const tTJSVariant *param, iTJSDispatch2 *objthis)
{
	if(!GetValidity())
		return TJS_E_INVALIDOBJECT;

	// operation about the member
	// processing line is the same as above function

	if(membername == NULL)
	{
		return TJS_E_INVALIDTYPE;
	}

	tjs_uint32 op = flag & TJS_OP_MASK;

	if(op!=TJS_OP_INC && op!=TJS_OP_DEC && param == NULL)
		return TJS_E_INVALIDPARAM;

	if(op<TJS_OP_MIN || op>TJS_OP_MAX)
		return TJS_E_INVALIDPARAM;

	tTJSSymbolData * data = Find(membername, hint);

	if(!data)
	{
		if(CallMissing)
		{
			// call default operation
			return inherited::Operation(flag, membername, hint, result, param, objthis);
		}
	}

	if(!data) return TJS_E_MEMBERNOTFOUND; // not found

	if(GetValue(data).Type() == tvtObject)
	{
		tjs_error hr;

		tTJSVariantClosure tvclosure;
		tvclosure = GetValue(data).AsObjectClosureNoAddRef();
		if(tvclosure.Object)
		{
			iTJSDispatch2 * ot = TJS_SELECT_OBJTHIS(tvclosure, objthis);

			tTJSVariant tmp;
			hr = tvclosure.Object->PropGet(0, NULL, NULL, &tmp, ot);
			if(TJS_SUCCEEDED(hr))
			{
				TJSDoVariantOperation(op, tmp, param);

				hr = tvclosure.Object->PropSet(0, NULL, NULL, &tmp, ot);
				if(TJS_FAILED(hr)) return hr;

				if(result) result->CopyRef(tmp);

				return TJS_S_OK;
			}
			else if(hr != TJS_E_NOTIMPL && hr != TJS_E_INVALIDTYPE &&
				hr != TJS_E_INVALIDOBJECT)
			{
				return hr;
			}
		}
	}


	CheckObjectClosureRemove(GetValue(data));

	tTJSVariant &tmp = GetValue(data);
	try
	{
		TJSDoVariantOperation(op, tmp, param);
	}
	catch(...)
	{
		CheckObjectClosureAdd(GetValue(data));
		throw;
	}
	CheckObjectClosureAdd(GetValue(data));

	if(result) result->CopyRef(tmp);

	return TJS_S_OK;

}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD
tTJSCustomObject::NativeInstanceSupport(tjs_uint32 flag, tjs_int32 classid,
		iTJSNativeInstance **pointer)
{
	if(flag == TJS_NIS_GETINSTANCE)
	{
		// search "classid"
		for(tjs_int i=0; i<TJS_MAX_NATIVE_CLASS; i++)
		{
			if(ClassIDs[i] == classid)
			{
				*pointer = ClassInstances[i];
				return TJS_S_OK;
			}
		}
		return TJS_E_FAIL;
	}

	if(flag == TJS_NIS_REGISTER)
	{
		// search for the empty place
		for(tjs_int i=0; i<TJS_MAX_NATIVE_CLASS; i++)
		{
			if(ClassIDs[i] == -1)
			{
				// found... writes there
				ClassIDs[i] = classid;
				ClassInstances[i] = *pointer;
				return TJS_S_OK;
			}
		}
		return TJS_E_FAIL;
	}

	return TJS_E_NOTIMPL;
}
//---------------------------------------------------------------------------
tjs_error TJS_INTF_METHOD 
tTJSCustomObject::ClassInstanceInfo(tjs_uint32 flag, tjs_uint num, tTJSVariant *value)
{
	switch(flag)
	{
	case TJS_CII_ADD:
	  {
		// add value
		ttstr name = value->AsStringNoAddRef();
		if(TJSObjectHashMapEnabled() && ClassNames.size() == 0)
			TJSObjectHashSetType(this, TJS_W("instance of class ") + name);
				// First class name is used for the object classname
				// because the order of the class name
				// registration is from descendant to ancestor.
		ClassNames.push_back(name);
		return TJS_S_OK;
	  }

	case TJS_CII_GET:
	  {
		// get value
		if(num>=ClassNames.size()) return TJS_E_FAIL;
		*value = ClassNames[num];
		return TJS_S_OK;
	  }

	case TJS_CII_SET_FINALIZE:
	  {
		// set 'finalize' method name
		finalize_name = *value;
		CallFinalize = !finalize_name.IsEmpty();
		return TJS_S_OK;
	  }

	case TJS_CII_SET_MISSING:
	  {
		// set 'missing' method name
		missing_name = *value;
		CallMissing = !missing_name.IsEmpty();
		return TJS_S_OK;
	  }


	}

	return TJS_E_NOTIMPL;
}
//---------------------------------------------------------------------------


//---------------------------------------------------------------------------
// TJSCreateCustomObject
//---------------------------------------------------------------------------
iTJSDispatch2 * TJSCreateCustomObject()
{
	// utility function; returns newly created empty tTJSCustomObject
	return new tTJSCustomObject();
}
//---------------------------------------------------------------------------


}

