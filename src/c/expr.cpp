//--------------------------------------------------------------------------------------------------
// File		: expr.cpp
// Desc		: huzc の式の、型の検査
//--------------------------------------------------------------------------------------------------
#include "expr.h"

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// IsConst
// Desc		: 数の定数か
// Param	: 式
// Return	: 定数なら true
//--------------------------------------------------------------------------------------------------
static bool IsConst(const NODE *x)
{
	return ((x->op == CNODE_INT) || (x->op == CNODE_FLOAT));
}
//--------------------------------------------------------------------------------------------------
// IsFailed
// Desc		: エラーになった式か
// Param	: 式
// Return	: エラーなら true
//--------------------------------------------------------------------------------------------------
static bool IsFailed(const NODE *x)
{
	return (x->op == CNODE_ERROR);
}
//--------------------------------------------------------------------------------------------------
// IsRecord
// Desc		: 構造体の値か
// Param	: 式
// Return	: 構造体なら true
//--------------------------------------------------------------------------------------------------
static bool IsRecord(const NODE *x)
{
	return (x->type->kind == CTYPE_RECORD);
}
//--------------------------------------------------------------------------------------------------
// isNull
// Desc		: 値が 0 の、整数の定数か
// Param	: 式
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isNull(const NODE *x)
{
	return ((x->op == CNODE_INT) && (x->value == 0) && isInteger(x->type));
}
//--------------------------------------------------------------------------------------------------
// Narrow
// Desc		: 整数を、型の大きさに切り詰めて、32ビットに広げる
// Param	: 型
//			: 値
// Return	: 値
//--------------------------------------------------------------------------------------------------
static u32 Narrow(const CTYPE *type, u32 value)
{
	switch (type->kind) {
	case CTYPE_CHAR:
		return ((u32)(s32)(signed char)value);
	case CTYPE_UCHAR:
		return (value & 0xFF);
	case CTYPE_SHORT:
		return ((u32)(s32)(s16)value);
	case CTYPE_USHORT:
		return (value & 0xFFFF);
	default:
		return (value);
	}
}
//--------------------------------------------------------------------------------------------------
// FloatToInt
// Desc		: 実数を、整数の型にする。範囲の外は、V810 にない値なので、決めた値にする
// Param	: 型
//			: 値
// Return	: 値
//--------------------------------------------------------------------------------------------------
static u32 FloatToInt(const CTYPE *type, float number)
{
	if (!((number > -2147483904.0f) && (number < 4294967296.0f))) {
		return (0x80000000);
	}
	return (Narrow(type, (u32)(s64)number));
}
//--------------------------------------------------------------------------------------------------
// IsTrue
// Desc		: 数の定数が、0 でないか
// Param	: 定数
// Return	: 0 でなければ true
//--------------------------------------------------------------------------------------------------
static bool IsTrue(const NODE *x)
{
	return ((x->op == CNODE_FLOAT) ? (x->number != 0) : (x->value != 0));
}
//--------------------------------------------------------------------------------------------------
// IntMath
// Desc		: 整数の定数の計算
// Param	: 演算
//			: 符号がないなら true
//			: 左
//			: 右
//			: 結果の格納先
// Return	: 計算できたら true。0 での割り算なら false
//--------------------------------------------------------------------------------------------------
static bool IntMath(CNodeOp op, bool isUnsigned, u32 a, u32 b, u32 *out)
{
	s32 sa = (s32)a;
	s32 sb = (s32)b;
	switch (op) {
	case CNODE_ADD:		*out = a + b;	break;
	case CNODE_SUB:		*out = a - b;	break;
	case CNODE_MUL:		*out = a * b;	break;
	case CNODE_AND:		*out = a & b;	break;
	case CNODE_OR:		*out = a | b;	break;
	case CNODE_XOR:		*out = a ^ b;	break;
	case CNODE_SHL:		*out = a << (b & 31);	break;
	case CNODE_SHR:		*out = isUnsigned ? (a >> (b & 31)) : (u32)(sa >> (b & 31));	break;
	case CNODE_EQ:		*out = (a == b);	break;
	case CNODE_NE:		*out = (a != b);	break;
	case CNODE_LT:		*out = isUnsigned ? (a < b) : (sa < sb);	break;
	case CNODE_GT:		*out = isUnsigned ? (a > b) : (sa > sb);	break;
	case CNODE_LE:		*out = isUnsigned ? (a <= b) : (sa <= sb);	break;
	case CNODE_GE:		*out = isUnsigned ? (a >= b) : (sa >= sb);	break;
	case CNODE_DIV:
	case CNODE_MOD:
		if (b == 0) {
			return (false);
		}
		if (isUnsigned) {
			*out = (op == CNODE_DIV) ? (a / b) : (a % b);
		}
		else if (b == 0xFFFFFFFF) {
			// 0x80000000 / -1 で、パソコン側が止まらないようにする 
			*out = (op == CNODE_DIV) ? (0 - a) : 0;
		}
		else {
			*out = (u32)((op == CNODE_DIV) ? (sa / sb) : (sa % sb));
		}
		break;
	default:
		return (false);
	}
	return (true);
}

//--------------------------------------------------------------------------------------------------
// ExprBuilder
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
ExprBuilder::ExprBuilder(UNIT *unit, MessageList *messages)
	: mUnit(unit)
	, mMessages(messages)
	, mLine(0)
{
}
//--------------------------------------------------------------------------------------------------
// ~ExprBuilder
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
ExprBuilder::~ExprBuilder()
{
}
//--------------------------------------------------------------------------------------------------
// Add
// Desc		: 節を1つ作る
// Param	: 種類
//			: 型
//			: 左
//			: 右
//			: 3つ目
// Return	: 節
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Add(CNodeOp op, const CTYPE *type, NODE *left, NODE *right, NODE *third)
{
	NODE n;
	n.op = op;
	n.type = type;
	n.left = left;
	n.right = right;
	n.third = third;
	n.symbol = nullptr;
	n.value = 0;
	n.number = 0;
	n.offset = 0;
	n.bitPos = 0;
	n.bitWidth = 0;
	n.sub = CNODE_ERROR;
	n.calcType = nullptr;
	n.line = mLine;
	mUnit->nodes.push_back(n);
	return (&mUnit->nodes.back());
}
//--------------------------------------------------------------------------------------------------
// failed
// Desc		: エラーになった式を作る。これを使った式では、もうエラーを出さない
// Param	: なし
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::failed()
{
	return (Add(CNODE_ERROR, Basic(CTYPE_INT)));
}
//--------------------------------------------------------------------------------------------------
// Error
// Desc		: エラーを出して、エラーになった式を作る
// Param	: 番号
//			: 名前。なければ nullptr
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Error(CErrorNumber number, const std::string *name)
{
	mMessages->error(number, name);
	return (failed());
}
//--------------------------------------------------------------------------------------------------
// integer
// Desc		: 整数の定数を作る
// Param	: 型
//			: 値
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::integer(const CTYPE *type, u32 value)
{
	NODE *n = Add(CNODE_INT, type);
	n->value = Narrow(type, value);
	return (n);
}
//--------------------------------------------------------------------------------------------------
// number
// Desc		: 実数の定数を作る
// Param	: 値
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::number(float value)
{
	NODE *n = Add(CNODE_FLOAT, Basic(CTYPE_FLOAT));
	n->number = value;
	return (n);
}
//--------------------------------------------------------------------------------------------------
// symbol
// Desc		: 名前の式を作る
// Param	: 名前
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::symbol(SYMBOL *symbol)
{
	if (symbol->kind == CSYM_ENUM) {
		return (integer(Basic(CTYPE_INT), (u32)symbol->value));
	}
	symbol->used = true;
	NODE *n = Add(CNODE_SYMBOL, symbol->type);
	n->symbol = symbol;
	return (n);
}
//--------------------------------------------------------------------------------------------------
// value
// Desc		: 値にする。配列と関数は番地にして、型の外側の修飾を取る
// Param	: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::value(NODE *x)
{
	if (IsFailed(x)) {
		return (x);
	}
	if ((x->type->kind == CTYPE_ARRAY) || (x->type->kind == CTYPE_FUNCTION)) {
		if ((x->op == CNODE_SYMBOL) && (x->symbol->reg != CREG_NONE)) {
			return (Error(CERR_REGISTER_ADDRESS, &x->symbol->name));
		}
		const CTYPE *base = (x->type->kind == CTYPE_ARRAY) ? x->type->base : x->type;
		if (x->op == CNODE_DEREF) {
			return (Cast(mUnit->types.pointer(base), x->left));
		}
		for (NODE *p = x; p != nullptr; p = (p->op == CNODE_MEMBER) ? p->left : nullptr) {
			if (p->op == CNODE_SYMBOL) {
				p->symbol->addressTaken = true;
			}
		}
		return (Add(CNODE_ADDRESS, mUnit->types.pointer(base), x));
	}
	return (x);
}
//--------------------------------------------------------------------------------------------------
// Cast
// Desc		: 検査しないで、型を変える。定数なら計算する
// Param	: 型
//			: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Cast(const CTYPE *type, NODE *x)
{
	type = mUnit->types.unqualified(type);
	const CTYPE *from = x->type;
	if ((type->kind == from->kind) && ((type->kind <= CTYPE_FLOAT) || (isPointer(type) && (type->base == from->base)))) {
		return (x);
	}
	if (x->op == CNODE_FLOAT) {
		return (isInteger(type) ? integer(type, FloatToInt(type, x->number)) : Add(CNODE_CAST, type, x));
	}
	if (x->op == CNODE_INT) {
		if (type->kind == CTYPE_FLOAT) {
			return (number(isUnsigned(from) ? (float)x->value : (float)(s32)x->value));
		}
		if (isScalar(type)) {
			return (integer(type, x->value));
		}
	}
	if (isPointer(type) && isPointer(from)) {
		if ((x->op == CNODE_ADDRESS) || (x->op == CNODE_CAST)) {
			// 番地は同じなので、型だけを変えたものを作る 
			NODE *n = Add(x->op, type, x->left);
			return (n);
		}
	}
	return (Add(CNODE_CAST, type, x));
}
//--------------------------------------------------------------------------------------------------
// Promote
// Desc		: char と short を int にする
// Param	: 値の式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Promote(NODE *x)
{
	// 32ビットより短いビットフィールドも、unsigned でも int になる 
	bool isShortField = (x->op == CNODE_MEMBER) && (x->bitWidth != 0) && (x->bitWidth < 32);
	return ((isInteger(x->type) && ((sizeOf(x->type) < 4) || isShortField)) ? Cast(Basic(CTYPE_INT), x) : x);
}
//--------------------------------------------------------------------------------------------------
// CommonType
// Desc		: 2つの数を計算するときの型
// Param	: 左
//			: 右
// Return	: 型
//--------------------------------------------------------------------------------------------------
const CTYPE *ExprBuilder::CommonType(NODE *left, NODE *right)
{
	left = Promote(left);
	right = Promote(right);
	if ((left->type->kind == CTYPE_FLOAT) || (right->type->kind == CTYPE_FLOAT)) {
		return (Basic(CTYPE_FLOAT));
	}
	return (Basic(((left->type->kind == CTYPE_UINT) || (right->type->kind == CTYPE_UINT)) ? CTYPE_UINT : CTYPE_INT));
}
//--------------------------------------------------------------------------------------------------
// CheckOperand
// Desc		: 数かポインタの値か。違えばエラーを出す
// Param	: 値の式
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool ExprBuilder::CheckOperand(const NODE *x)
{
	if (IsFailed(x)) {
		return (false);
	}
	if (x->type->kind == CTYPE_VOID) {
		mMessages->error(CERR_VOID_EXPR);
		return (false);
	}
	if (IsRecord(x)) {
		mMessages->error(CERR_STRUCT);
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// HasConst
// Desc		: 構造体の中に、const のメンバーがあるか
// Param	: 型
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
static bool HasConst(const CTYPE *type)
{
	while (type->kind == CTYPE_ARRAY) {
		type = type->base;
	}
	if ((type->qual & CQUAL_CONST) != 0) {
		return (true);
	}
	if (type->kind == CTYPE_RECORD) {
		for (size_t i = 0; i < type->record->members.size(); i++) {
			if (HasConst(type->record->members[i].type)) {
				return (true);
			}
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// CheckLvalue
// Desc		: 代入できる式か。違えばエラーを出す
// Param	: 式
//			: 初期化なら true（const でもよい）
// Return	: 正しければ true
//--------------------------------------------------------------------------------------------------
bool ExprBuilder::CheckLvalue(const NODE *x, bool initialize)
{
	if (IsFailed(x)) {
		return (false);
	}
	const NODE *base = x;
	while (base->op == CNODE_MEMBER) {
		base = base->left;
	}
	if (((base->op != CNODE_SYMBOL) && (base->op != CNODE_DEREF)) || (x->type->kind == CTYPE_ARRAY) || (x->type->kind == CTYPE_FUNCTION)) {
		mMessages->error(CERR_LVALUE);
		return (false);
	}
	if (x->type->kind == CTYPE_VOID) {
		mMessages->error(CERR_VOID_EXPR);
		return (false);
	}
	if (!isComplete(x->type)) {
		mMessages->error(CERR_INCOMPLETE);
		return (false);
	}
	if (!initialize && HasConst(x->type)) {
		mMessages->error(CERR_CONST, (base->op == CNODE_SYMBOL) ? &base->symbol->name : nullptr);
		return (false);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// member
// Desc		: . と ->
// Param	: 左の式
//			: メンバーの名前
//			: -> なら true
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::member(NODE *base, const std::string *name, bool arrow)
{
	if (arrow) {
		base = value(base);
		if (IsFailed(base)) {
			return (base);
		}
		if (!isPointer(base->type) || (base->type->base->kind != CTYPE_RECORD)) {
			return (Error(CERR_STRUCT_REF, name));
		}
		base = deref(base);
	}
	if (IsFailed(base)) {
		return (base);
	}
	if (!IsRecord(base)) {
		return (Error(CERR_STRUCT_REF, name));
	}
	const CRECORD *record = base->type->record;
	if (!record->complete) {
		return (Error(CERR_INCOMPLETE, &record->tag));
	}
	for (size_t i = 0; i < record->members.size(); i++) {
		const CMEMBER *m = &record->members[i];
		if (m->name != *name) {
			continue;
		}
		NODE *n = Add(CNODE_MEMBER, mUnit->types.qualified(m->type, base->type->qual), base);
		n->offset = m->offset;
		n->bitPos = m->bitPos;
		n->bitWidth = m->bitWidth;
		return (n);
	}
	return (Error(CERR_MEMBER, name));
}
//--------------------------------------------------------------------------------------------------
// index
// Desc		: 添え字
// Param	: 左の式
//			: [ ] の中
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::index(NODE *left, NODE *right)
{
	NODE *sum = binary(CNODE_ADD, left, right);
	if (IsFailed(sum)) {
		return (sum);
	}
	if (!isPointer(sum->type)) {
		return (Error(CERR_OPERAND));
	}
	return (deref(sum));
}
//--------------------------------------------------------------------------------------------------
// address
// Desc		: &
// Param	: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::address(NODE *x)
{
	if (IsFailed(x)) {
		return (x);
	}
	if (x->type->kind == CTYPE_FUNCTION) {
		return (value(x));
	}
	NODE *base = x;
	while (base->op == CNODE_MEMBER) {
		base = base->left;
	}
	if (((base->op != CNODE_SYMBOL) && (base->op != CNODE_DEREF)) || (x->bitWidth != 0)) {
		return (Error(CERR_ADDRESS));
	}
	if (base->op == CNODE_SYMBOL) {
		if ((base->symbol->storage == CSTORE_REGISTER) || (base->symbol->reg != CREG_NONE)) {
			return (Error(CERR_REGISTER_ADDRESS, &base->symbol->name));
		}
		base->symbol->addressTaken = true;
	}
	if (x->op == CNODE_DEREF) {
		return (Cast(mUnit->types.pointer(x->type), x->left));
	}
	return (Add(CNODE_ADDRESS, mUnit->types.pointer(x->type), x));
}
//--------------------------------------------------------------------------------------------------
// deref
// Desc		: *
// Param	: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::deref(NODE *x)
{
	x = value(x);
	if (IsFailed(x)) {
		return (x);
	}
	if (!isPointer(x->type)) {
		return (Error(isScalar(x->type) ? CERR_OPERAND : CERR_INDIRECT));
	}
	if ((x->op == CNODE_ADDRESS) && (x->type->base == x->left->type)) {
		return (x->left);
	}
	return (Add(CNODE_DEREF, x->type->base, x));
}
//--------------------------------------------------------------------------------------------------
// cast
// Desc		: （型）式
// Param	: 型
//			: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::cast(const CTYPE *type, NODE *x)
{
	x = value(x);
	if (IsFailed(x)) {
		return (x);
	}
	if (type->kind == CTYPE_VOID) {
		return (Add(CNODE_CAST, Basic(CTYPE_VOID), x));
	}
	if ((type->kind == CTYPE_RECORD) || IsRecord(x)) {
		return (Error(CERR_STRUCT));
	}
	if (!isScalar(type)) {
		return (Error(CERR_CAST));
	}
	if (!CheckOperand(x)) {
		return (failed());
	}
	if ((isPointer(type) && (x->type->kind == CTYPE_FLOAT)) || (isPointer(x->type) && (type->kind == CTYPE_FLOAT))) {
		return (Error(CERR_POINTER_CONV));
	}
	NODE *n = Cast(type, x);
	if (n == x) {
		// 同じ型でも、代入できない式にする 
		n = IsConst(x) ? x : Add(CNODE_CAST, mUnit->types.unqualified(type), x);
	}
	return (n);
}
//--------------------------------------------------------------------------------------------------
// unary
// Desc		: - と ~ と !
// Param	: 演算
//			: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::unary(CNodeOp op, NODE *x)
{
	x = value(x);
	if (!CheckOperand(x)) {
		return (failed());
	}
	if (op == CNODE_LOGNOT) {
		if (IsConst(x)) {
			return (integer(Basic(CTYPE_INT), IsTrue(x) ? 0 : 1));
		}
		return (Add(op, Basic(CTYPE_INT), x));
	}
	if (isPointer(x->type)) {
		return (Error(CERR_POINTER));
	}
	x = Promote(x);
	if (x->type->kind == CTYPE_FLOAT) {
		if (op == CNODE_NOT) {
			return (Error(CERR_FLOAT));
		}
		return ((x->op == CNODE_FLOAT) ? number(-x->number) : Add(op, x->type, x));
	}
	if (x->op == CNODE_INT) {
		return (integer(x->type, (op == CNODE_NEG) ? (0 - x->value) : ~x->value));
	}
	return (Add(op, mUnit->types.unqualified(x->type), x));
}
//--------------------------------------------------------------------------------------------------
// Arithmetic
// Desc		: 数どうしの計算
// Param	: 演算
//			: 左の値
//			: 右の値
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Arithmetic(CNodeOp op, NODE *left, NODE *right)
{
	bool shift = (op == CNODE_SHL) || (op == CNODE_SHR);
	const CTYPE *type = shift ? Promote(left)->type : CommonType(left, right);
	if ((op == CNODE_MOD) || shift || (op == CNODE_AND) || (op == CNODE_OR) || (op == CNODE_XOR)) {
		if ((left->type->kind == CTYPE_FLOAT) || (right->type->kind == CTYPE_FLOAT)) {
			return (Error(CERR_FLOAT));
		}
	}
	left = Cast(type, left);
	right = shift ? Promote(right) : Cast(type, right);
	if ((left->op == CNODE_INT) && (right->op == CNODE_INT)) {
		u32 result;
		if (!IntMath(op, isUnsigned(type), left->value, right->value, &result)) {
			return (Error(CERR_DIVIDE));
		}
		return (integer(type, result));
	}
	if ((left->op == CNODE_FLOAT) && (right->op == CNODE_FLOAT)) {
		float a = left->number;
		float b = right->number;
		if ((op == CNODE_DIV) && (b == 0)) {
			return (Error(CERR_DIVIDE));
		}
		return (number((op == CNODE_ADD) ? (a + b) : ((op == CNODE_SUB) ? (a - b) : ((op == CNODE_MUL) ? (a * b) : (a / b)))));
	}
	return (Add(op, mUnit->types.unqualified(type), left, right));
}
//--------------------------------------------------------------------------------------------------
// Scale
// Desc		: ポインタに足す数を、バイト数にする
// Param	: 整数の値
//			: ポインタの型
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Scale(NODE *x, const CTYPE *pointer)
{
	const CTYPE *base = pointer->base;
	u32 size = sizeOf(base);
	if ((base->kind == CTYPE_VOID) || (base->kind == CTYPE_FUNCTION)) {
		mMessages->warning(CWARN_SIZE);
		size = 1;
	}
	else if (!isComplete(base)) {
		return (Error(CERR_INCOMPLETE));
	}
	x = Cast(Basic(CTYPE_INT), Promote(x));
	return ((size == 1) ? x : Arithmetic(CNODE_MUL, x, integer(Basic(CTYPE_INT), size)));
}
//--------------------------------------------------------------------------------------------------
// PointerMath
// Desc		: ポインタの足し算と引き算
// Param	: 演算
//			: 左の値
//			: 右の値
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::PointerMath(CNodeOp op, NODE *left, NODE *right)
{
	if ((op == CNODE_ADD) && !isPointer(left->type)) {
		NODE *t = left;
		left = right;
		right = t;
	}
	if (((op != CNODE_ADD) && (op != CNODE_SUB)) || !isPointer(left->type) || (right->type->kind == CTYPE_FLOAT) || ((op == CNODE_ADD) && isPointer(right->type))) {
		return (Error(CERR_POINTER));
	}
	if (!isPointer(right->type)) {
		right = Scale(right, left->type);
		return (IsFailed(right) ? right : (isNull(right) ? Cast(left->type, left) : Add(op, mUnit->types.unqualified(left->type), left, right)));
	}
	CheckPointers(left->type, right->type);
	NODE *size = Scale(integer(Basic(CTYPE_INT), 1), left->type);
	if (IsFailed(size)) {
		return (size);
	}
	if (size->value == 0) {
		return (Error(CERR_DIVIDE));
	}
	NODE *bytes = Add(CNODE_SUB, Basic(CTYPE_INT), left, right);
	return ((size->value == 1) ? bytes : Add(CNODE_DIV, Basic(CTYPE_INT), bytes, size));
}
//--------------------------------------------------------------------------------------------------
// CheckPointers
// Desc		: 2つのポインタが、同じ型を指しているか。違えば警告を出す
// Param	: ポインタの型
//			: ポインタの型
// Return	: なし
//--------------------------------------------------------------------------------------------------
void ExprBuilder::CheckPointers(const CTYPE *a, const CTYPE *b)
{
	if ((a->base->kind != CTYPE_VOID) && (b->base->kind != CTYPE_VOID) && !isCompatible(a->base, b->base)) {
		mMessages->warning(CWARN_POINTER_CONV);
	}
}
//--------------------------------------------------------------------------------------------------
// CheckRange
// Desc		: char や short と、入らない定数を比べていたら、警告を出す
// Param	: 比較
//			: 比べる値
//			: 定数の側
// Return	: なし
//--------------------------------------------------------------------------------------------------
void ExprBuilder::CheckRange(CNodeOp op, const NODE *x, const NODE *constant)
{
	(void)op;
	if ((constant->op != CNODE_INT) || (x->op == CNODE_INT) || !isInteger(x->type) || (sizeOf(x->type) >= 4)) {
		return;
	}
	if (Narrow(x->type, constant->value) != constant->value) {
		mMessages->warning(CWARN_COMPARE);
	}
}
//--------------------------------------------------------------------------------------------------
// Compare
// Desc		: 比較
// Param	: 演算
//			: 左の値
//			: 右の値
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::Compare(CNodeOp op, NODE *left, NODE *right)
{
	const CTYPE *type;
	if (isPointer(left->type) || isPointer(right->type)) {
		if ((left->type->kind == CTYPE_FLOAT) || (right->type->kind == CTYPE_FLOAT)) {
			return (Error(CERR_POINTER));
		}
		if (isPointer(left->type) && isPointer(right->type)) {
			CheckPointers(left->type, right->type);
		}
		else if (!isNull(isPointer(left->type) ? right : left)) {
			mMessages->warning(CWARN_TYPE_CONV);
		}
		type = isPointer(left->type) ? left->type : right->type;
	}
	else {
		CheckRange(op, left, right);
		CheckRange(op, right, left);
		type = CommonType(left, right);
	}
	left = Cast(type, left);
	right = Cast(type, right);
	if ((left->op == CNODE_INT) && (right->op == CNODE_INT)) {
		u32 result = 0;
		IntMath(op, isUnsigned(type) || isPointer(type), left->value, right->value, &result);
		return (integer(Basic(CTYPE_INT), result));
	}
	if ((left->op == CNODE_FLOAT) && (right->op == CNODE_FLOAT)) {
		float a = left->number;
		float b = right->number;
		bool result = (op == CNODE_EQ) ? (a == b) : ((op == CNODE_NE) ? (a != b) : ((op == CNODE_LT) ? (a < b) : ((op == CNODE_GT) ? (a > b) : ((op == CNODE_LE) ? (a <= b) : (a >= b)))));
		return (integer(Basic(CTYPE_INT), result ? 1 : 0));
	}
	return (Add(op, Basic(CTYPE_INT), left, right));
}
//--------------------------------------------------------------------------------------------------
// binary
// Desc		: 2つの項の演算（論理演算と代入を除く）
// Param	: 演算
//			: 左
//			: 右
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::binary(CNodeOp op, NODE *left, NODE *right)
{
	left = value(left);
	right = value(right);
	bool ok = CheckOperand(left);
	if (!CheckOperand(right) || !ok) {
		return (failed());
	}
	if ((op >= CNODE_EQ) && (op <= CNODE_GE)) {
		return (Compare(op, left, right));
	}
	if (isPointer(left->type) || isPointer(right->type)) {
		return (PointerMath(op, left, right));
	}
	return (Arithmetic(op, left, right));
}
//--------------------------------------------------------------------------------------------------
// condition
// Desc		: 条件にする
// Param	: 式
// Return	: 値の式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::condition(NODE *x)
{
	x = value(x);
	if (!IsFailed(x) && (x->type->kind == CTYPE_VOID)) {
		return (Error(CERR_VOID_VALUE));
	}
	return (CheckOperand(x) ? x : failed());
}
//--------------------------------------------------------------------------------------------------
// logical
// Desc		: && と
// Param	: 
//			: 。左が定数で、結果が決まるときは、計算する
//			: 演算
//			: 左
//			: 右
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::logical(CNodeOp op, NODE *left, NODE *right)
{
	left = condition(left);
	right = condition(right);
	if (IsFailed(left) || IsFailed(right)) {
		return (failed());
	}
	if (IsConst(left)) {
		if (IsTrue(left) == (op == CNODE_LOGOR)) {
			return (integer(Basic(CTYPE_INT), (op == CNODE_LOGOR) ? 1 : 0));
		}
		if (IsConst(right)) {
			return (integer(Basic(CTYPE_INT), IsTrue(right) ? 1 : 0));
		}
	}
	return (Add(op, Basic(CTYPE_INT), left, right));
}
//--------------------------------------------------------------------------------------------------
// conditional
// Desc		: ? :
// Param	: 条件
//			: 真のとき
//			: 偽のとき
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::conditional(NODE *cond, NODE *left, NODE *right)
{
	cond = condition(cond);
	left = value(left);
	right = value(right);
	if (IsFailed(cond) || IsFailed(left) || IsFailed(right)) {
		return (failed());
	}
	const CTYPE *type;
	if ((left->type->kind == CTYPE_VOID) && (right->type->kind == CTYPE_VOID)) {
		type = left->type;
	}
	else if (IsRecord(left) && IsRecord(right)) {
		if (left->type->record != right->type->record) {
			return (Error(CERR_STRUCT_TYPE));
		}
		type = mUnit->types.unqualified(left->type);
	}
	else {
		if (!CheckOperand(left) || !CheckOperand(right)) {
			return (failed());
		}
		if (isPointer(left->type) && isPointer(right->type)) {
			CheckPointers(left->type, right->type);
			type = (right->type->base->kind == CTYPE_VOID) ? right->type : left->type;
		}
		else if (isPointer(left->type) || isPointer(right->type)) {
			const NODE *other = isPointer(left->type) ? right : left;
			if (other->type->kind == CTYPE_FLOAT) {
				return (Error(CERR_POINTER_CONV));
			}
			if (!isNull(other)) {
				mMessages->warning(CWARN_TYPE_CONV);
			}
			type = isPointer(left->type) ? left->type : right->type;
		}
		else {
			type = CommonType(left, right);
		}
		left = Cast(type, left);
		right = Cast(type, right);
	}
	if (IsConst(cond)) {
		// どちらかを選ぶ。代入できる式には、しない 
		NODE *x = IsTrue(cond) ? left : right;
		return (IsConst(x) ? x : Add(CNODE_CAST, mUnit->types.unqualified(type), x));
	}
	return (Add(CNODE_COND, mUnit->types.unqualified(type), cond, left, right));
}
//--------------------------------------------------------------------------------------------------
// comma
// Desc		: ,
// Param	: 左
//			: 右
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::comma(NODE *left, NODE *right)
{
	left = value(left);
	right = value(right);
	if (IsFailed(left) || IsFailed(right)) {
		return (failed());
	}
	return (Add(CNODE_COMMA, mUnit->types.unqualified(right->type), left, right));
}
//--------------------------------------------------------------------------------------------------
// convert
// Desc		: 代入できる形に変換する
// Param	: 変換する型
//			: 式
//			: 使うところ
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::convert(const CTYPE *type, NODE *x, CConvert kind)
{
	x = value(x);
	if (IsFailed(x)) {
		return (x);
	}
	if (x->type->kind == CTYPE_VOID) {
		return (Error(CERR_VOID_EXPR));
	}
	if ((type->kind == CTYPE_RECORD) || IsRecord(x)) {
		if ((type->kind != CTYPE_RECORD) || !IsRecord(x)) {
			return (Error(CERR_STRUCT));
		}
		if (type->record != x->type->record) {
			return (Error(CERR_STRUCT_TYPE));
		}
		if (kind == CCONV_ARGUMENT) {
			mMessages->warning(CWARN_STRUCT_ARG);
		}
		return (x);
	}
	if (!isScalar(type)) {
		return (Error(CERR_OPERAND));
	}
	if (isPointer(type) && isPointer(x->type)) {
		CheckPointers(type, x->type);
	}
	else if (isPointer(type) || isPointer(x->type)) {
		if ((type->kind == CTYPE_FLOAT) || (x->type->kind == CTYPE_FLOAT)) {
			return (Error(CERR_POINTER_CONV));
		}
		if (!(isPointer(type) && isNull(x))) {
			mMessages->warning((kind == CCONV_ARGUMENT) ? CWARN_ARGUMENT : CWARN_TYPE_CONV);
		}
	}
	return (Cast(type, x));
}
//--------------------------------------------------------------------------------------------------
// assign
// Desc		: 代入
// Param	: 複合代入の演算。ふつうの代入なら CNODE_ERROR
//			: 左
//			: 右
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::assign(CNodeOp op, NODE *left, NODE *right)
{
	if (!CheckLvalue(left, false)) {
		return (failed());
	}
	const CTYPE *type = mUnit->types.unqualified(left->type);
	if (op == CNODE_ERROR) {
		right = convert(type, right, CCONV_ASSIGN);
		return (IsFailed(right) ? right : Add(CNODE_ASSIGN, type, left, right));
	}
	// 左 op 右 を作ってみて、検査と、右の変換と、計算の型に使う 
	right = value(right);
	if (!CheckOperand(left) || !CheckOperand(right)) {
		return (failed());
	}
	NODE *n;
	if (isPointer(type)) {
		if (isPointer(right->type)) {
			return (Error(CERR_POINTER));
		}
		NODE *sum = PointerMath(op, left, right);
		if (IsFailed(sum)) {
			return (sum);
		}
		n = Add(CNODE_ASSIGNOP, type, left, (sum->op == op) ? sum->right : integer(Basic(CTYPE_INT), 0));
		n->calcType = type;
		n->sub = op;
		return (n);
	}
	if (isPointer(right->type)) {
		mMessages->warning(CWARN_TYPE_CONV);
		right = Cast(Basic(CTYPE_UINT), right);
	}
	NODE *result = Arithmetic(op, left, right);
	if (IsFailed(result)) {
		return (result);
	}
	bool shift = (op == CNODE_SHL) || (op == CNODE_SHR);
	n = Add(CNODE_ASSIGNOP, type, left, shift ? Promote(right) : Cast(result->type, right));
	n->calcType = result->type;
	n->sub = op;
	return (n);
}
//--------------------------------------------------------------------------------------------------
// increment
// Desc		: ++ と --
// Param	: CNODE_ADD か CNODE_SUB
//			: 式
//			: 後ろに付いているなら true
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::increment(CNodeOp op, NODE *x, bool postfix)
{
	NODE *n = assign(op, x, integer(Basic(CTYPE_INT), 1));
	if (!IsFailed(n) && postfix) {
		n->op = CNODE_POSTFIX;
	}
	return (n);
}
//--------------------------------------------------------------------------------------------------
// CallBuiltin
// Desc		: __INPORTB など
// Param	: 名前
//			: 引数
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::CallBuiltin(SYMBOL *symbol, std::vector<NODE *> *args)
{
	size_t count = (symbol->value >= CBUILTIN_OUT_B) ? 2 : 1;
	if (args->size() != count) {
		return (Error((args->size() < count) ? CERR_FEW_ARGS : CERR_MANY_ARGS, &symbol->name));
	}
	NODE *n = Add(CNODE_BUILTIN, symbol->type->base);
	n->value = (u32)symbol->value;
	for (size_t i = 0; i < count; i++) {
		n->args.push_back(convert(Basic(CTYPE_UINT), (*args)[i], CCONV_ARGUMENT));
		if (IsFailed(n->args.back())) {
			return (failed());
		}
	}
	return (n);
}
//--------------------------------------------------------------------------------------------------
// call
// Desc		: 関数を呼ぶ
// Param	: 関数
//			: 引数
// Return	: 式
//--------------------------------------------------------------------------------------------------
NODE *ExprBuilder::call(NODE *function, std::vector<NODE *> *args)
{
	if ((function->op == CNODE_SYMBOL) && (function->symbol->kind == CSYM_BUILTIN)) {
		return (CallBuiltin(function->symbol, args));
	}
	const std::string *name = (function->op == CNODE_SYMBOL) ? &function->symbol->name : nullptr;
	function = value(function);
	if (IsFailed(function)) {
		return (function);
	}
	if (!isPointer(function->type) || (function->type->base->kind != CTYPE_FUNCTION)) {
		return (Error(CERR_CALL, name));
	}
	const CTYPE *type = function->type->base;
	if ((type->base->kind != CTYPE_VOID) && !isComplete(type->base)) {
		return (Error(CERR_INCOMPLETE));
	}
	NODE *n = Add(CNODE_CALL, mUnit->types.unqualified(type->base), function);
	bool ok = true;
	if (type->oldStyle) {
		mMessages->warning(CWARN_NO_PROTOTYPE, name);
	}
	else if (args->size() < type->params.size()) {
		return (Error(CERR_FEW_ARGS, name));
	}
	else if ((args->size() > type->params.size()) && !type->variadic) {
		return (Error(CERR_MANY_ARGS, name));
	}
	for (size_t i = 0; i < args->size(); i++) {
		NODE *a = value((*args)[i]);
		if (!type->oldStyle && (i < type->params.size())) {
			a = convert(type->params[i], a, CCONV_ARGUMENT);
		}
		else if (!IsFailed(a)) {
			// 型が分からないところは、int に広げるだけ。float は float のまま 
			a = Promote(a);
			a = convert(mUnit->types.unqualified(a->type), a, CCONV_ARGUMENT);
		}
		ok = ok && !IsFailed(a);
		n->args.push_back(a);
	}
	return (ok ? n : failed());
}
//--------------------------------------------------------------------------------------------------
// evaluate
// Desc		: 定数の式を計算する。番地の定数でもよい
// Param	: 式
//			: 結果の格納先
// Return	: 定数なら true
//--------------------------------------------------------------------------------------------------
bool ExprBuilder::evaluate(const NODE *x, CONSTANT *out) const
{
	CONSTANT a = { nullptr, 0, false, 0 };
	CONSTANT b = a;
	*out = a;
	switch (x->op) {
	case CNODE_INT:
		out->value = x->value;
		return (true);
	case CNODE_FLOAT:
		out->isFloat = true;
		out->number = x->number;
		return (true);
	case CNODE_ADDRESS: {
		const NODE *p = x->left;
		u32 offset = 0;
		while (p->op == CNODE_MEMBER) {
			offset += p->offset;
			p = p->left;
		}
		if (p->op == CNODE_DEREF) {
			if (!evaluate(p->left, out)) {
				return (false);
			}
			out->value += offset;
			return (!out->isFloat);
		}
		if ((p->op != CNODE_SYMBOL) || ((p->symbol->storage != CSTORE_STATIC) && (p->symbol->storage != CSTORE_EXTERN))) {
			return (false);
		}
		out->symbol = p->symbol;
		out->value = offset;
		return (true);
	}
	case CNODE_CAST:
		if (!evaluate(x->left, out)) {
			return (false);
		}
		if (out->symbol != nullptr) {
			return (sizeOf(x->type) == 4 && (x->type->kind != CTYPE_FLOAT));
		}
		if (out->isFloat) {
			if (x->type->kind != CTYPE_FLOAT) {
				out->value = FloatToInt(x->type, out->number);
				out->isFloat = false;
			}
			return (isScalar(x->type));
		}
		if (x->type->kind == CTYPE_FLOAT) {
			out->isFloat = true;
			out->number = isUnsigned(x->left->type) ? (float)out->value : (float)(s32)out->value;
			return (true);
		}
		out->value = Narrow(x->type, out->value);
		return (isScalar(x->type));
	case CNODE_COND:
		if (!evaluate(x->left, &a) || (a.symbol != nullptr)) {
			return (false);
		}
		return (evaluate((a.isFloat ? (a.number != 0) : (a.value != 0)) ? x->right : x->third, out));
	case CNODE_NEG:
	case CNODE_NOT:
	case CNODE_LOGNOT:
		if (!evaluate(x->left, &a) || (a.symbol != nullptr) || a.isFloat) {
			return (false);
		}
		out->value = (x->op == CNODE_NEG) ? (0 - a.value) : ((x->op == CNODE_NOT) ? ~a.value : (a.value == 0));
		return (true);
	default:
		break;
	}
	if ((x->op < CNODE_ADD) || (x->op > CNODE_GE) || !evaluate(x->left, &a) || !evaluate(x->right, &b) || a.isFloat || b.isFloat) {
		return (false);
	}
	if (a.symbol != nullptr) {
		if ((x->op == CNODE_ADD) && (b.symbol == nullptr)) {
			out->symbol = a.symbol;
			out->value = a.value + b.value;
			return (true);
		}
		if ((x->op == CNODE_SUB) && ((b.symbol == nullptr) || (b.symbol == a.symbol))) {
			out->symbol = (b.symbol == nullptr) ? a.symbol : nullptr;
			out->value = a.value - b.value;
			return (true);
		}
		return (false);
	}
	if (b.symbol != nullptr) {
		if (x->op != CNODE_ADD) {
			return (false);
		}
		out->symbol = b.symbol;
		out->value = a.value + b.value;
		return (true);
	}
	return (IntMath(x->op, isUnsigned(x->left->type) || isPointer(x->left->type), a.value, b.value, &out->value));
}

}	// c
}	// c62dev
