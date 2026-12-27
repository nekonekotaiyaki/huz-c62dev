//--------------------------------------------------------------------------------------------------
// File		: parser_init.cpp
// Desc		: huzc の構文解析のうち、初期値
//
// 出典: C90 の 6.5.7。中かっこは、省略できる
// 【CAUTION】
//   - 文字列が配列より長いときは、警告を出して、入る分だけにする（fxcc と同じ）。終わりの 0 だけが入らないときも、警告を出す
//--------------------------------------------------------------------------------------------------
#include "parser.h"

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// IsCharArray
// Desc		: char の配列か
// Param	: 型
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsCharArray(const CTYPE *type)
{
	return ((type->kind == CTYPE_ARRAY) && ((type->base->kind == CTYPE_CHAR) || (type->base->kind == CTYPE_UCHAR)));
}
//--------------------------------------------------------------------------------------------------
// IsAggregate
// Desc		: 配列か構造体か
// Param	: 型
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsAggregate(const CTYPE *type)
{
	return ((type->kind == CTYPE_ARRAY) || (type->kind == CTYPE_RECORD));
}
//--------------------------------------------------------------------------------------------------
// ParseInitializer
// Desc		: = の後ろの、初期値を読む
// Param	: 変数。inits に入れる
//			: 定数でなければならないなら true
// Return	: 変数の型。要素の数がない配列は、数を入れた型
//--------------------------------------------------------------------------------------------------
const CTYPE *Parser::ParseInitializer(SYMBOL *symbol, bool constant)
{
	const CTYPE *type = symbol->type;
	SYMBOL *oldSymbol = mInitSymbol;
	bool oldConstant = mInitConstant;
	NODE *oldPending = mPending;
	mInitSymbol = symbol;
	mInitConstant = constant;
	mPending = nullptr;
	symbol->inits.clear();
	u32 count = InitObject(type, 0, true);
	mInitSymbol = oldSymbol;
	mInitConstant = oldConstant;
	mPending = oldPending;
	if ((type->kind == CTYPE_ARRAY) && type->unknown) {
		type = mUnit->types.array(type->base, (count == 0) ? 1 : count, false);
	}
	return (type);
}
//--------------------------------------------------------------------------------------------------
// InitObject
// Desc		: 1つのもの（変数、要素、メンバー）の初期値を読む
// Param	: 型
//			: 変数の先頭からの場所
//			: 変数の全体なら true
// Return	: 配列なら、要素の数
//--------------------------------------------------------------------------------------------------
u32 Parser::InitObject(const CTYPE *type, u32 offset, bool top)
{
	u32 count = 0;
	if (!Enter()) {
		Leave();
		return (0);
	}
	if ((mPending == nullptr) && Is("{")) {
		Advance();
		if (IsAggregate(type)) {
			if (InitString(type, offset, &count)) {
				Accept(",");
				if (!Is("}") && !mPanic) {
					Error(CERR_MANY_INIT, &mInitSymbol->name);
				}
			}
			else {
				count = InitList(type, offset, true);
			}
		}
		else if (Is("{")) {
			Error(CERR_INITIALIZE, &mInitSymbol->name);
		}
		else {
			InitScalar(type, offset, 0, 0);
			if (Accept(",") && !Is("}")) {
				Error(CERR_INIT_OVERFLOW, &mInitSymbol->name);
			}
		}
		if (!mPanic) {
			SkipBraces();
			Expect("}");
		}
	}
	else if (InitString(type, offset, &count)) {
		// 文字列だけで終わり 
	}
	else if (!IsAggregate(type)) {
		InitScalar(type, offset, 0, 0);
	}
	else {
		if (mPending == nullptr) {
			mPending = ParseAssignment();
		}
		if (mPanic) {
			mPending = nullptr;
		}
		else if ((type->kind == CTYPE_RECORD) && (mPending->type->kind == CTYPE_RECORD)) {
			INITITEM item = { type, offset, 0, 0, mExpr.convert(type, mPending, CCONV_ASSIGN), std::string() };
			mPending = nullptr;
			if (mInitConstant) {
				Error(CERR_INITIALIZE, &mInitSymbol->name);
			}
			mInitSymbol->inits.push_back(item);
		}
		else if (top) {
			if (mPending->op != CNODE_ERROR) {
				Error(CERR_INITIALIZE, &mInitSymbol->name);
			}
			mPending = nullptr;
		}
		else {
			count = InitList(type, offset, false);
		}
	}
	Leave();
	return (count);
}
//--------------------------------------------------------------------------------------------------
// NextItem
// Desc		: 次の初期値があれば、, を読む
// Param	: { } の中を直接読んでいるなら true
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool Parser::NextItem(bool braced)
{
	(void)braced;
	if (mPanic || !Is(",") || IsAt(PeekToken(1), "}")) {
		return (false);
	}
	Advance();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// SkipBraces
// Desc		: } の前に残っているものを読み飛ばす。あれば、エラーを出す
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::SkipBraces()
{
	u32 depth = 0;
	Accept(",");
	if (!Is("}") && (Token()->kind != CTOK_END) && !Is(";")) {
		if (mMessages->errorCount() == 0) {
			Error(CERR_MANY_INIT, &mInitSymbol->name);
		}
		while ((Token()->kind != CTOK_END) && !Is(";") && !(Is("}") && (depth == 0))) {
			depth += Is("{") ? 1 : 0;
			depth -= Is("}") ? 1 : 0;
			Advance();
		}
	}
}
//--------------------------------------------------------------------------------------------------
// InitList
// Desc		: 配列か構造体の、中身を順に読む
// Param	: 型
//			: 場所
//			: { } の中なら true。省略してあるなら false
// Return	: 配列なら、読んだ要素の数
//--------------------------------------------------------------------------------------------------
u32 Parser::InitList(const CTYPE *type, u32 offset, bool braced)
{
	if (type->kind == CTYPE_ARRAY) {
		u32 size = sizeOf(type->base);
		u32 i = 0;
		for (;;) {
			InitObject(type->base, offset + i * size, false);
			i++;
			if (mPanic || (!type->unknown && (i >= type->count)) || !NextItem(braced)) {
				return (i);
			}
		}
	}
	const CRECORD *record = type->record;
	bool first = true;
	for (size_t i = 0; i < record->members.size(); i++) {
		const CMEMBER *m = &record->members[i];
		if (m->name.empty()) {
			continue;
		}
		if (!first && !NextItem(braced)) {
			break;
		}
		first = false;
		if (m->bitWidth == 0) {
			InitObject(m->type, offset + m->offset, false);
		}
		else {
			bool brace = (mPending == nullptr) && Accept("{");
			InitScalar(m->type, offset + m->offset, m->bitPos, m->bitWidth);
			if (brace) {
				Accept(",");
				Expect("}");
			}
		}
		if (mPanic || record->isUnion) {
			break;
		}
	}
	return (0);
}
//--------------------------------------------------------------------------------------------------
// InitScalar
// Desc		: 数かポインタの初期値を、1つ読む
// Param	: 型
//			: 場所
//			: ビットの場所
//			: ビットの幅。ビットフィールドでなければ 0
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Parser::InitScalar(const CTYPE *type, u32 offset, u32 bitPos, u32 bitWidth)
{
	u32 line = Token()->line;
	NODE *x = mPending;
	mPending = nullptr;
	if (x == nullptr) {
		x = ParseAssignment();
	}
	if (mPanic) {
		return;
	}
	Mark(line);
	x = mExpr.convert(type, x, CCONV_ASSIGN);
	CONSTANT c;
	if (mInitConstant && (x->op != CNODE_ERROR)) {
		bool ok = mExpr.evaluate(x, &c);
		// 番地は、4バイトの場所にしか置けない 
		if (!ok || ((c.symbol != nullptr) && ((sizeOf(type) != 4) || (bitWidth != 0)))) {
			Error(CERR_INITIALIZE, &mInitSymbol->name);
		}
		else if (c.symbol == nullptr) {
			x = c.isFloat ? mExpr.number(c.number) : mExpr.integer(type, c.value);
		}
	}
	MarkHere();
	INITITEM item = { type, offset, bitPos, bitWidth, x, std::string() };
	mInitSymbol->inits.push_back(item);
}
//--------------------------------------------------------------------------------------------------
// InitString
// Desc		: char の配列に入れる文字列なら、読む
// Param	: 型
//			: 場所
//			: 要素の数の格納先
// Return	: 文字列なら true
//--------------------------------------------------------------------------------------------------
bool Parser::InitString(const CTYPE *type, u32 offset, u32 *count)
{
	if (!IsCharArray(type)) {
		return (false);
	}
	INITITEM item = { type, offset, 0, 0, nullptr, std::string() };
	if (mPending != nullptr) {
		if ((mPending->op != CNODE_SYMBOL) || (mPending->symbol->kind != CSYM_STRING)) {
			return (false);
		}
		item.bytes = mPending->symbol->inits[0].bytes;
		mPending = nullptr;
	}
	else {
		const CTOKEN *next = PeekToken(1);
		if ((Token()->kind != CTOK_STRING) || !(IsAt(next, ",") || IsAt(next, "}") || IsAt(next, ";"))) {
			return (false);
		}
		item.bytes = Token()->text;
		item.bytes.push_back(0);
		Advance();
	}
	if (type->unknown) {
		item.type = mUnit->types.array(type->base, (u32)item.bytes.size(), false);
	}
	else {
		if (item.bytes.size() > type->count) {
			mMessages->warning(CWARN_STRING, &mInitSymbol->name);
		}
		item.bytes.resize(type->count, 0);
	}
	*count = item.type->count;
	mInitSymbol->inits.push_back(item);
	return (true);
}

}	// c
}	// c62dev
