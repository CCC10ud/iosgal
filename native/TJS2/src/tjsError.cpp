#include <string>
#include <cstdlib>
#include <cstdio>
//---------------------------------------------------------------------------
/*
	TJS2 Script Engine
	Copyright (C) 2000 W.Dee <dee@kikyou.info> and contributors

	See details of license at "license.txt"
*/
//---------------------------------------------------------------------------
// TJS2's C++ exception class and exception message
//---------------------------------------------------------------------------
#include "tjsCommHead.h"
#include <execinfo.h>
#include <stdio.h>
#include <stdlib.h>


#include "tjsScriptBlock.h"
#include "tjsError.h"
#include "tjs.h"

#define TJS_MAX_TRACE_TEXT_LEN 1500

namespace TJS
{
extern const tjs_char *GalBoxCurCtx;

//---------------------------------------------------------------------------
// TJSGetExceptionObject : retrieves TJS 'Exception' object
//---------------------------------------------------------------------------
void TJSGetExceptionObject(tTJS *tjs, tTJSVariant *res, tTJSVariant &msg,
	tTJSVariant *trace/* trace is optional */)
{
	if(!res) return; // not prcess

	// retrieve class "Exception" from global
	iTJSDispatch2 *global = tjs->GetGlobalNoAddRef();
	tTJSVariant val;
	static tTJSString Exception_name(TJS_W("Exception"));
	tjs_error hr = global->PropGet(0, Exception_name.c_str(),
		Exception_name.GetHint(), &val, global);
	if(TJS_FAILED(hr)) TJS_eTJSError(TJSExceptionNotFound);
	// create an Exception object
	iTJSDispatch2 *excpobj;
	tTJSVariantClosure clo = val.AsObjectClosureNoAddRef();
	tTJSVariant *pmsg = &msg;
	hr = clo.CreateNew(0, NULL, NULL, &excpobj, 1, &pmsg, clo.ObjThis);
	if(TJS_FAILED(hr)) TJS_eTJSError(TJSExceptionNotFound);
	if(trace)
	{
		static tTJSString trace_name(TJS_W("trace"));
		excpobj->PropSet(TJS_MEMBERENSURE, trace_name.c_str(), trace_name.GetHint(),
			trace, excpobj);
	}
	*res = tTJSVariant(excpobj, excpobj);
	excpobj->Release();
}
//---------------------------------------------------------------------------



//---------------------------------------------------------------------------
// eTJSScriptException
//---------------------------------------------------------------------------
eTJSScriptError::tScriptBlockHolder::tScriptBlockHolder(tTJSScriptBlock *block)
{
	Block = block;
	Block->AddRef();
}
//---------------------------------------------------------------------------
eTJSScriptError::tScriptBlockHolder::~tScriptBlockHolder()
{
	Block->Release();
}
//---------------------------------------------------------------------------
eTJSScriptError::tScriptBlockHolder::tScriptBlockHolder(
		const tScriptBlockHolder &Holder)
{
	Block = Holder.Block;
	Block->AddRef();
}
//---------------------------------------------------------------------------
eTJSScriptError::eTJSScriptError(const ttstr &  Msg,
	tTJSScriptBlock *block, tjs_int pos) :
		eTJSError(Msg), Block(block), Position(pos)
{
}
//---------------------------------------------------------------------------
tjs_int eTJSScriptError::GetSourceLine() const
{
	return Block.Block->SrcPosToLine(Position) +1;
}
//---------------------------------------------------------------------------
const tjs_char * eTJSScriptError::GetBlockName() const
{
	const tjs_char * name = Block.Block->GetName() ;
	return name ? name : TJS_W("");
}
//---------------------------------------------------------------------------
bool eTJSScriptError::AddTrace(tTJSScriptBlock *block, tjs_int srcpos)
{
	tjs_int len = Trace.GetLen();
	if(len >= TJS_MAX_TRACE_TEXT_LEN) return false;

	if(len != 0) Trace += TJS_W(" <-- ");
	Trace += block->GetLineDescriptionString(srcpos);

	return true;
}
//---------------------------------------------------------------------------
bool eTJSScriptError::AddTrace(tTJSInterCodeContext *context, tjs_int codepos)
{
	tjs_int len = Trace.GetLen();
	if(len >= TJS_MAX_TRACE_TEXT_LEN) return false;

	if(len != 0) Trace += TJS_W(" <-- ");
	Trace += context->GetPositionDescriptionString(codepos);

	return true;
}
//---------------------------------------------------------------------------
bool eTJSScriptError::AddTrace(const ttstr & data)
{
	tjs_int len = Trace.GetLen();
	if(len >= TJS_MAX_TRACE_TEXT_LEN) return false;
	if(len != 0) Trace += TJS_W(" <-- ");
	Trace += data;
	return true;
}
//---------------------------------------------------------------------------




//---------------------------------------------------------------------------
// throw helper functions
//---------------------------------------------------------------------------
//---------------------------------------------------------------------------
static void TJSReportExceptionSource(const ttstr &msg, tTJSScriptBlock *block,
	tjs_int srcpos)
{
	if(TJSEnableDebugMode)
	{
		tTJS *tjs = block->GetTJS();
		tjs->OutputExceptionToConsole((msg + TJS_W(" at ") +
			block->GetLineDescriptionString(srcpos)).c_str());
	}
}
//---------------------------------------------------------------------------
static void TJSReportExceptionSource(const ttstr &msg,
	tTJSInterCodeContext *context, tjs_int codepos)
{
	if(TJSEnableDebugMode)
	{
		tTJS *tjs = context->GetBlock()->GetTJS();
		tjs->OutputExceptionToConsole((msg + TJS_W(" at ") +
			context->GetPositionDescriptionString(codepos)).c_str());
	}
}
//---------------------------------------------------------------------------
void TJS_eTJS() { throw eTJS(); }
//---------------------------------------------------------------------------
static void GalBoxLogThrow(const char *what, const ttstr *msg)
{
	if(!std::getenv("GALBOX_EXC_LOG")) return;
	char mb[400]; int k = 0;
	if(msg) for(const tjs_char *q = msg->c_str(); *q && k < 380; ++q) mb[k++] = (*q < 128) ? (char)*q : '?';
	mb[k] = 0;
	extern const tjs_char *GalBoxCurCtx;
	char cb[120]; int ck = 0;
	if(GalBoxCurCtx) for(const tjs_char *q = GalBoxCurCtx; *q && ck < 110; ++q) cb[ck++] = (*q < 128) ? (char)*q : '?';
	cb[ck] = 0;
	std::fprintf(stderr, "[throw] %s ctx=%s msg=%s\n", what, cb, mb);
}

void TJS_eTJSError(const ttstr & msg) { GalBoxLogThrow("eTJSError", &msg); throw eTJSError(msg); }
void TJS_eTJSError(const tjs_char* msg) { throw eTJSError(msg); }
//---------------------------------------------------------------------------
void TJS_eTJSVariantError(const ttstr & msg) { throw eTJSVariantError(msg); }
void TJS_eTJSVariantError(const tjs_char * msg) { throw eTJSVariantError(msg); }
//---------------------------------------------------------------------------
void TJS_eTJSScriptError(const ttstr &msg, tTJSScriptBlock *block, tjs_int srcpos)
{
	// M227：语法错误只报 "Syntax error"，不带脚本名。给日志补上 block 名。
	if(std::getenv("GALBOX_EXC_LOG") && block)
	{
		char nb[200]; int k = 0;
		const tjs_char *bn = block->GetName();
		if(bn) for(const tjs_char *q = bn; *q && k < 190; ++q) nb[k++] = (*q < 128) ? (char)*q : '?';
		nb[k] = 0;
		std::fprintf(stderr, "[throw-block] name=%s pos=%d\n", nb, (int)srcpos);
	}
	GalBoxLogThrow("eTJSScriptError", &msg);
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSScriptError(msg, block, srcpos);
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptError(const tjs_char *msg, tTJSScriptBlock *block, tjs_int srcpos)
{
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSScriptError(msg, block, srcpos);
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptError(const ttstr &msg, tTJSInterCodeContext *context, tjs_int codepos)
{
	TJSReportExceptionSource(msg, context, codepos);
	throw eTJSScriptError(msg, context->GetBlock(), context->CodePosToSrcPos(codepos));
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptError(const tjs_char *msg, tTJSInterCodeContext *context, tjs_int codepos)
{
	TJSReportExceptionSource(msg, context, codepos);
	throw eTJSScriptError(msg, context->GetBlock(), context->CodePosToSrcPos(codepos));
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptException(const ttstr &msg, tTJSScriptBlock *block,
	tjs_int srcpos, tTJSVariant &val)
{
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSScriptException(msg, block, srcpos, val);
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptException(const tjs_char *msg, tTJSScriptBlock *block,
	tjs_int srcpos, tTJSVariant &val)
{
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSScriptException(msg, block, srcpos, val);
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptException(const ttstr &msg, tTJSInterCodeContext *context,
	tjs_int codepos, tTJSVariant &val)
{
	TJSReportExceptionSource(msg, context, codepos);
	throw eTJSScriptException(msg, context->GetBlock(), context->CodePosToSrcPos(codepos), val);
}
//---------------------------------------------------------------------------
void TJS_eTJSScriptException(const tjs_char *msg, tTJSInterCodeContext *context,
	tjs_int codepos, tTJSVariant &val)
{
	TJSReportExceptionSource(msg, context, codepos);
	throw eTJSScriptException(msg, context->GetBlock(), context->CodePosToSrcPos(codepos), val);
}
//---------------------------------------------------------------------------
void TJS_eTJSCompileError(const ttstr & msg, tTJSScriptBlock *block, tjs_int srcpos)
{
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSCompileError(msg, block, srcpos);
}
//---------------------------------------------------------------------------
void TJS_eTJSCompileError(const tjs_char *msg, tTJSScriptBlock *block, tjs_int srcpos)
{
	TJSReportExceptionSource(msg, block, srcpos);
	throw eTJSCompileError(msg, block, srcpos);
}
//---------------------------------------------------------------------------


//---------------------------------------------------------------------------
void TJSThrowFrom_tjs_error(tjs_error hr, const tjs_char *name)
{
	// raise an exception descripted as tjs_error
	// name = variable name ( otherwide it can be NULL )

	switch(hr)
	{
	case TJS_E_MEMBERNOTFOUND:
	  {
		if(std::getenv("GALBOX_OP_RING")) {
			const char *w = std::getenv("GALBOX_MISS_NAME");
			bool hit = false;
			if(name && w && *w) {
				std::wstring sn((const wchar_t*)name);
				std::wstring sw(w, w + strlen(w));
				hit = sn.find(sw) != std::wstring::npos;
			}
			if(hit) {
				std::fprintf(stderr, "[miss] %ls ctx=%ls\n",
				             (const wchar_t*)name,
				             GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
				if(std::getenv("GALBOX_ERR_BT")) {
					void *bt[8]; int nbt = backtrace(bt, 8);
					backtrace_symbols_fd(bt, nbt, 2);
				}
			}
		}
		if(name)
		{
			ttstr str(TJSMemberNotFound);
			str.Replace(TJS_W("%1"), name);
			TJS_eTJSError(str);
		}
		else
		{
			TJS_eTJSError(TJSMemberNotFoundNoNameGiven);
		}
	  }
	case TJS_E_NOTIMPL:
		TJS_eTJSError(TJSNotImplemented);
	case TJS_E_INVALIDPARAM:
		TJS_eTJSError(TJSInvalidParam);
	case TJS_E_BADPARAMCOUNT:
		TJS_eTJSError(TJSBadParamCount);
	case TJS_E_INVALIDTYPE:
		if(std::getenv("GALBOX_ERR_BT")) {
			std::fprintf(stderr, "[invtype] name=%ls ctx=%ls\n",
				(const wchar_t*)(name ? name : TJS_W("(null)")),
				GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : TJS_W("(null)"));
			void *bt[16]; int nbt = backtrace(bt, 16);
			backtrace_symbols_fd(bt, nbt, 2);
		}
		TJS_eTJSError(TJSInvalidType);
	case TJS_E_ACCESSDENYED:
		if(std::getenv("GALBOX_OP_RING"))
			std::fprintf(stderr, "[deny] name=%ls ctx=%ls\n", (const wchar_t*)(name ? name : TJS_W("(null)")),
				GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
		TJS_eTJSError(TJSAccessDenyed);
	case TJS_E_INVALIDOBJECT:
		if(std::getenv("GALBOX_OP_RING"))
			std::fprintf(stderr, "[invobj] name=%ls ctx=%ls\n", (const wchar_t*)(name ? name : TJS_W("(null)")),
				GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
		TJS_eTJSError(TJSInvalidObject);
	case TJS_E_NATIVECLASSCRASH:
		if(std::getenv("GALBOX_OP_RING"))
			std::fprintf(stderr, "[natcrash] name=%ls ctx=%ls\n", (const wchar_t*)(name ? name : TJS_W("(null)")),
				GalBoxCurCtx ? (const wchar_t*)GalBoxCurCtx : L"(null)");
		TJS_eTJSError(TJSNativeClassCrash);
	default:
		if(TJS_FAILED(hr))
		{
			// M80 诊断：未知错误码要能看到访问的名字和调用栈。
			if(std::getenv("GALBOX_ERR_BT"))
			{
				fprintf(stderr, "[err] tjs_error %08X name=%ls\n", (unsigned)hr,
				        (const wchar_t*)(name ? name : TJS_W("(null)")));
				void *bt[16];
				int n = backtrace(bt, 16);
				backtrace_symbols_fd(bt, n, 2);
			}
			tjs_char buf[256];
			TJS_sprintf(buf, TJS_W("Unknown failure : %08X"), hr);
			TJS_eTJSError(buf);
		}
	}
}
//---------------------------------------------------------------------------


//---------------------------------------------------------------------------
// error messages  ( can be localized )
//---------------------------------------------------------------------------
ttstr TJSNonamedException = TJS_W("No-named exception");
//---------------------------------------------------------------------------
} // namespace TJS


#define TJS_DECL_MESSAGE_BODY
#undef tjsErrorH
#include "tjsError.h"
//---------------------------------------------------------------------------

