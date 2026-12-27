//--------------------------------------------------------------------------------------------------
// File		: vartype.cpp
// Desc		: huzc の型
//--------------------------------------------------------------------------------------------------
#include "vartype.h"

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// TypeTable
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
TypeTable::TypeTable()
{
	for (int i = CTYPE_VOID; i <= CTYPE_FLOAT; i++) {
		mBasic[i] = Add((CTypeKind)i);
	}
}
//--------------------------------------------------------------------------------------------------
// ~TypeTable
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
TypeTable::~TypeTable()
{
}
//--------------------------------------------------------------------------------------------------
// Add
// Desc		: 新しい型を1つ作る
// Param	: 種類
// Return	: 作った型
//--------------------------------------------------------------------------------------------------
CTYPE *TypeTable::Add(CTypeKind kind)
{
	CTYPE t;
	t.kind = kind;
	t.qual = 0;
	t.base = nullptr;
	t.count = 0;
	t.unknown = false;
	t.record = nullptr;
	t.variadic = false;
	t.oldStyle = false;
	mTypes.push_back(t);
	return (&mTypes.back());
}
//--------------------------------------------------------------------------------------------------
// basic
// Desc		: void から float までの型を返す
// Param	: 種類
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::basic(CTypeKind kind) const
{
	return (mBasic[kind]);
}
//--------------------------------------------------------------------------------------------------
// pointer
// Desc		: ポインタの型を作る
// Param	: ポインタの先の型
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::pointer(const CTYPE *base)
{
	CTYPE *t = Add(CTYPE_POINTER);
	t->base = base;
	return (t);
}
//--------------------------------------------------------------------------------------------------
// array
// Desc		: 配列の型を作る
// Param	: 要素の型
//			: 要素の数
//			: 数が書いてないなら true
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::array(const CTYPE *base, u32 count, bool unknown)
{
	CTYPE *t = Add(CTYPE_ARRAY);
	t->base = base;
	t->count = count;
	t->unknown = unknown;
	return (t);
}
//--------------------------------------------------------------------------------------------------
// function
// Desc		: 関数の型を作る
// Param	: 戻り値の型
//			: 引数の型
//			: ... があるなら true
//			: 引数の型が書いてないなら true
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::function(const CTYPE *result, const std::vector<const CTYPE *> *params, bool variadic, bool oldStyle)
{
	CTYPE *t = Add(CTYPE_FUNCTION);
	t->base = result;
	t->params = *params;
	t->variadic = variadic;
	t->oldStyle = oldStyle;
	return (t);
}
//--------------------------------------------------------------------------------------------------
// record
// Desc		: 構造体の型を作る
// Param	: 構造体
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::record(CRECORD *record)
{
	CTYPE *t = Add(CTYPE_RECORD);
	t->record = record;
	return (t);
}
//--------------------------------------------------------------------------------------------------
// qualified
// Desc		: 修飾を足した型を返す
// Param	: 元の型
//			: 足す修飾
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::qualified(const CTYPE *type, u32 qual)
{
	if ((type->kind == CTYPE_FUNCTION) || ((type->qual | qual) == type->qual)) {
		return (type);
	}
	CTYPE *t = Add(type->kind);
	*t = *type;
	if (type->kind == CTYPE_ARRAY) {
		t->base = qualified(type->base, qual);
	}
	else {
		t->qual |= qual;
	}
	return (t);
}
//--------------------------------------------------------------------------------------------------
// unqualified
// Desc		: 一番外側の修飾を取った型を返す
// Param	: 元の型
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *TypeTable::unqualified(const CTYPE *type)
{
	if (type->qual == 0) {
		return (type);
	}
	if (type->kind <= CTYPE_FLOAT) {
		return (mBasic[type->kind]);
	}
	CTYPE *t = Add(type->kind);
	*t = *type;
	t->qual = 0;
	return (t);
}
//--------------------------------------------------------------------------------------------------
// newRecord
// Desc		: 構造体を1つ作る。中身は、後で入れる
// Param	: タグの名前
//			: union なら true
// Return	: 構造体
//--------------------------------------------------------------------------------------------------
CRECORD *TypeTable::newRecord(const std::string *tag, bool isUnion)
{
	CRECORD r;
	r.tag = *tag;
	r.isUnion = isUnion;
	r.complete = false;
	r.size = 0;
	r.align = 1;
	mRecords.push_back(r);
	return (&mRecords.back());
}
//--------------------------------------------------------------------------------------------------
// sizeOf
// Desc		: 型の大きさを返す
// Param	: 型
// Return	: バイト数。決まっていなければ 0
//--------------------------------------------------------------------------------------------------
u32 sizeOf(const CTYPE *type)
{
	switch (type->kind) {
	case CTYPE_CHAR:
	case CTYPE_UCHAR:
		return (1);
	case CTYPE_SHORT:
	case CTYPE_USHORT:
		return (2);
	case CTYPE_INT:
	case CTYPE_UINT:
	case CTYPE_FLOAT:
	case CTYPE_POINTER:
		return (4);
	case CTYPE_ARRAY:
		return (type->unknown ? 0 : (sizeOf(type->base) * type->count));
	case CTYPE_RECORD:
		return (type->record->size);
	default:
		return (0);
	}
}
//--------------------------------------------------------------------------------------------------
// alignOf
// Desc		: 型を置く境界を返す
// Param	: 型
// Return	: バイト数
//--------------------------------------------------------------------------------------------------
u32 alignOf(const CTYPE *type)
{
	switch (type->kind) {
	case CTYPE_ARRAY:
		return (alignOf(type->base));
	case CTYPE_RECORD:
		return (type->record->align);
	default:
		return ((sizeOf(type) == 0) ? 1 : sizeOf(type));
	}
}
//--------------------------------------------------------------------------------------------------
// isComplete
// Desc		: 大きさが決まっているか
// Param	: 型
// Return	: 決まっていれば true
//--------------------------------------------------------------------------------------------------
bool isComplete(const CTYPE *type)
{
	switch (type->kind) {
	case CTYPE_VOID:
	case CTYPE_FUNCTION:
		return (false);
	case CTYPE_ARRAY:
		return (!type->unknown && isComplete(type->base));
	case CTYPE_RECORD:
		return (type->record->complete);
	default:
		return (true);
	}
}
//--------------------------------------------------------------------------------------------------
// isInteger
// Desc		: 整数か
// Param	: 型
// Return	: 整数なら true
//--------------------------------------------------------------------------------------------------
bool isInteger(const CTYPE *type)
{
	return ((type->kind >= CTYPE_CHAR) && (type->kind <= CTYPE_UINT));
}
//--------------------------------------------------------------------------------------------------
// isUnsigned
// Desc		: 符号のない整数か
// Param	: 型
// Return	: 符号がなければ true
//--------------------------------------------------------------------------------------------------
bool isUnsigned(const CTYPE *type)
{
	return ((type->kind == CTYPE_UCHAR) || (type->kind == CTYPE_USHORT) || (type->kind == CTYPE_UINT));
}
//--------------------------------------------------------------------------------------------------
// isArithmetic
// Desc		: 数（整数か実数）か
// Param	: 型
// Return	: 数なら true
//--------------------------------------------------------------------------------------------------
bool isArithmetic(const CTYPE *type)
{
	return ((type->kind >= CTYPE_CHAR) && (type->kind <= CTYPE_FLOAT));
}
//--------------------------------------------------------------------------------------------------
// isPointer
// Desc		: ポインタか
// Param	: 型
// Return	: ポインタなら true
//--------------------------------------------------------------------------------------------------
bool isPointer(const CTYPE *type)
{
	return (type->kind == CTYPE_POINTER);
}
//--------------------------------------------------------------------------------------------------
// isScalar
// Desc		: 数かポインタか
// Param	: 型
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isScalar(const CTYPE *type)
{
	return (isArithmetic(type) || isPointer(type));
}
//--------------------------------------------------------------------------------------------------
// isCompatible
// Desc		: 同じ型とみなせるか。一番外側の修飾は見ない
// Param	: 型
//			: 型
// Return	: みなせるなら true
//--------------------------------------------------------------------------------------------------
bool isCompatible(const CTYPE *a, const CTYPE *b)
{
	if (a == b) {
		return (true);
	}
	if (a->kind != b->kind) {
		return (false);
	}
	switch (a->kind) {
	case CTYPE_POINTER:
		return (isCompatible(a->base, b->base));
	case CTYPE_ARRAY:
		return ((a->unknown || b->unknown || (a->count == b->count)) && isCompatible(a->base, b->base));
	case CTYPE_RECORD:
		return (a->record == b->record);
	case CTYPE_FUNCTION:
		if (!isCompatible(a->base, b->base)) {
			return (false);
		}
		if (a->oldStyle || b->oldStyle) {
			return (true);
		}
		if ((a->params.size() != b->params.size()) || (a->variadic != b->variadic)) {
			return (false);
		}
		for (size_t i = 0; i < a->params.size(); i++) {
			if (!isCompatible(a->params[i], b->params[i])) {
				return (false);
			}
		}
		return (true);
	default:
		return (true);
	}
}
//--------------------------------------------------------------------------------------------------
// typeName
// Desc		: 型を、外側から順に、文字にする
// Param	: 型
// Return	: 文字
//--------------------------------------------------------------------------------------------------
std::string typeName(const CTYPE *type)
{
	static const char *const Names[] = { "void", "char", "uchar", "short", "ushort", "int", "uint", "float" };
	std::string text;
	if ((type->qual & CQUAL_CONST) != 0) {
		text += "const ";
	}
	if ((type->qual & CQUAL_VOLATILE) != 0) {
		text += "volatile ";
	}
	if (type->kind <= CTYPE_FLOAT) {
		return (text + Names[type->kind]);
	}
	switch (type->kind) {
	case CTYPE_POINTER:
		return (text + "*" + typeName(type->base));
	case CTYPE_ARRAY:
		return (text + "[" + (type->unknown ? std::string() : std::to_string(type->count)) + "]" + typeName(type->base));
	case CTYPE_RECORD:
		return (text + (type->record->isUnion ? "union " : "struct ") + type->record->tag);
	default:
		break;
	}
	text += "(";
	for (size_t i = 0; i < type->params.size(); i++) {
		text += ((i == 0) ? "" : ",") + typeName(type->params[i]);
	}
	text += type->variadic ? ",...)" : (type->oldStyle ? "?)" : ")");
	return (text + typeName(type->base));
}

}	// c
}	// c62dev
