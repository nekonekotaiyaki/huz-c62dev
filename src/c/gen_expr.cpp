//--------------------------------------------------------------------------------------------------
// File		: gen_expr.cpp
// Desc		: huzc のコード生成のうち、式
//--------------------------------------------------------------------------------------------------
#include "gen.h"
#include <string.h>

namespace c62dev {
namespace c {

//--------------------------------------------------------------------------------------------------
// hasCall
// Desc		: 式の中に、関数の呼び出しがあるか
// Param	: 式
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool hasCall(const NODE *x)
{
	if (x == nullptr) {
		return (false);
	}
	if (x->op == CNODE_CALL) {
		return (true);
	}
	for (size_t i = 0; i < x->args.size(); i++) {
		if (hasCall(x->args[i])) {
			return (true);
		}
	}
	return (hasCall(x->left) || hasCall(x->right) || hasCall(x->third));
}
//--------------------------------------------------------------------------------------------------
// FloatBits
// Desc		: 実数の、32ビットの形
// Param	: 値
// Return	: 32ビット
//--------------------------------------------------------------------------------------------------
static u32 FloatBits(float number)
{
	u32 bits;
	memcpy(&bits, &number, 4);
	return (bits);
}
//--------------------------------------------------------------------------------------------------
// Log2
// Desc		: 2 の何乗か
// Param	: 値
// Return	: 乗数。2 のべき乗でなければ -1
//--------------------------------------------------------------------------------------------------
static int Log2(u32 value)
{
	for (int i = 0; i < 32; i++) {
		if (value == (1u << i)) {
			return (i);
		}
	}
	return (-1);
}
//--------------------------------------------------------------------------------------------------
// CondOf
// Desc		: 比較の演算の、条件
// Param	: 演算
//			: 比べる型
// Return	: 条件
//--------------------------------------------------------------------------------------------------
static CCond CondOf(CNodeOp op, const CTYPE *type)
{
	bool isUnsignedOrder = isUnsigned(type) || isPointer(type);
	switch (op) {
	case CNODE_EQ:
		return (CCOND_EQ);
	case CNODE_NE:
		return (CCOND_NE);
	case CNODE_LT:
		return (isUnsignedOrder ? CCOND_LO : CCOND_LT);
	case CNODE_GT:
		return (isUnsignedOrder ? CCOND_HI : CCOND_GT);
	case CNODE_LE:
		return (isUnsignedOrder ? CCOND_LS : CCOND_LE);
	default:
		return (isUnsignedOrder ? CCOND_HS : CCOND_GE);
	}
}
//--------------------------------------------------------------------------------------------------
// SwapCond
// Desc		: 左右を入れ替えたときの条件
// Param	: 条件
// Return	: 条件
//--------------------------------------------------------------------------------------------------
static CCond SwapCond(CCond cond)
{
	static const CCond Table[] = { CCOND_EQ, CCOND_NE, CCOND_GT, CCOND_LE, CCOND_LT, CCOND_GE, CCOND_HI, CCOND_LS, CCOND_LO, CCOND_HS };
	return (Table[cond]);
}
//--------------------------------------------------------------------------------------------------
// IsCompare
// Desc		: 比較の演算か
// Param	: 式
// Return	: 比較なら true
//--------------------------------------------------------------------------------------------------
static bool IsCompare(const NODE *x)
{
	return ((x->op >= CNODE_EQ) && (x->op <= CNODE_GE));
}

//--------------------------------------------------------------------------------------------------
// RegisterOf
// Desc		: レジスタに置いてある変数か
// Param	: 式
// Return	: 変数。違えば nullptr
//--------------------------------------------------------------------------------------------------
const SYMBOL *Generator::RegisterOf(const NODE *x) const
{
	if ((x->op != CNODE_SYMBOL) || (x->symbol->kind != CSYM_VARIABLE)) {
		return (nullptr);
	}
	if (x->symbol->reg != CREG_NONE) {
		return (x->symbol);
	}
	std::map<const SYMBOL *, HOME>::const_iterator it = mHomes.find(x->symbol);
	return (((it != mHomes.end()) && it->second.inReg) ? x->symbol : nullptr);
}
//--------------------------------------------------------------------------------------------------
// SkipNarrow
// Desc		: 関数の引数と戻り値のように、受け取る側で切り詰めるところでは、切り詰める変換を省く
// Param	: 式
// Return	: 式
//--------------------------------------------------------------------------------------------------
const NODE *Generator::SkipNarrow(const NODE *x) const
{
	while ((x->op == CNODE_CAST) && isInteger(x->type) && (sizeOf(x->type) < 4) && isInteger(x->left->type) && (sizeOf(x->left->type) >= sizeOf(x->type))) {
		x = x->left;
	}
	return (x);
}
//--------------------------------------------------------------------------------------------------
// PlaceOf
// Desc		: 代入できる式の、メモリーの場所
// Param	: 式
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::PlaceOf(const NODE *x)
{
	PLACE p = { CPLACE_NONE, 0, nullptr, 0, 0 };
	if (x->op == CNODE_SYMBOL) {
		std::map<const SYMBOL *, HOME>::const_iterator it = mHomes.find(x->symbol);
		p = (it != mHomes.end()) ? it->second.place : SymbolPlace(x->symbol, 0);
	}
	else if (x->op == CNODE_MEMBER) {
		p = RecordOf(x->left);
		p.offset += (s32)x->offset;
	}
	else {
		// *x。x が、定数を足したものなら、その分は場所に入れる 
		const NODE *base = x->left;
		s32 offset = 0;
		for (;;) {
			if ((base->op == CNODE_CAST) && isPointer(base->type) && isPointer(base->left->type)) {
				base = base->left;
			}
			else if (((base->op == CNODE_ADD) || (base->op == CNODE_SUB)) && (base->right->op == CNODE_INT)) {
				offset += (base->op == CNODE_ADD) ? (s32)base->right->value : (0 - (s32)base->right->value);
				base = base->left;
			}
			else {
				break;
			}
		}
		if (base->op == CNODE_ADDRESS) {
			p = ((base->left->type->kind == CTYPE_RECORD) && (base->left->op != CNODE_SYMBOL)) ? RecordOf(base->left) : PlaceOf(base->left);
			p.offset += offset;
			return (p);
		}
		OPERAND v = Value(base);
		if (!v.isReg) {
			return (ConstantPlace((u32)(v.value + offset)));
		}
		p = RegPlace(v.reg, offset);
	}
	return (p);
}
//--------------------------------------------------------------------------------------------------
// RecordOf
// Desc		: 構造体の値のある場所
// Param	: 式
// Return	: 場所
//--------------------------------------------------------------------------------------------------
PLACE Generator::RecordOf(const NODE *x)
{
	switch (x->op) {
	case CNODE_ASSIGN: {
		PLACE from = RecordOf(x->right);
		PLACE to = RecordOf(x->left);
		if (to.kind == CPLACE_SYMBOL) {
			to = RegPlace(AddressOf(&to), 0);
		}
		CopyBlock(to, from, sizeOf(x->type), alignOf(x->type));
		return (to);
	}
	case CNODE_CALL:
		return (RegPlace(Call(x).reg, 0));
	case CNODE_COMMA:
		Effect(x->left);
		return (RecordOf(x->right));
	case CNODE_CAST:
		return (RecordOf(x->left));
	case CNODE_COND: {
		int reg = NewReg();
		int other = newLabel();
		int end = newLabel();
		Branch(x->left, other, false);
		PLACE p = RecordOf(x->right);
		Move(reg, RegOperand(AddressOf(&p)));
		Jump(end);
		Label(other);
		p = RecordOf(x->third);
		Move(reg, RegOperand(AddressOf(&p)));
		Label(end);
		return (RegPlace(reg, 0));
	}
	default:
		return (PlaceOf(x));
	}
}
//--------------------------------------------------------------------------------------------------
// Convert
// Desc		: 数の型を変える
// Param	: 値
//			: 元の型
//			: 変える型
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Convert(OPERAND x, const CTYPE *from, const CTYPE *to)
{
	bool fromFloat = (from->kind == CTYPE_FLOAT);
	bool toFloat = (to->kind == CTYPE_FLOAT);
	const CTYPE *intType = mUnit->types.basic(CTYPE_INT);
	if (fromFloat && toFloat) {
		return (x);
	}
	if (toFloat) {
		int source = ToReg(x);
		int dst = NewReg();
		if (from->kind != CTYPE_UINT) {
			INST *i = Add(CIR_TO_FLOAT);
			i->dst = dst;
			i->a = RegOperand(source);
			return (RegOperand(dst));
		}
		// 一番上のビットがあるときは、半分にして変換してから、2倍にする。落ちるビットは、丸めのために残す 
		int other = newLabel();
		int end = newLabel();
		BranchIf(CCOND_LT, false, RegOperand(source), Constant(0), other);
		INST *i = Add(CIR_TO_FLOAT);
		i->dst = dst;
		i->a = RegOperand(source);
		Jump(end);
		Label(other);
		int low = CalcImmediate(CCALC_AND, source, 1);
		int half = NewReg();
		Move(half, RegOperand(source));
		i = Add(CIR_CALC);
		i->calc = CCALC_SHR;
		i->dst = half;
		i->b = Constant(1);
		i = Add(CIR_CALC);
		i->calc = CCALC_OR;
		i->dst = half;
		i->b = RegOperand(low);
		i = Add(CIR_TO_FLOAT);
		i->dst = dst;
		i->a = RegOperand(half);
		i = Add(CIR_CALC);
		i->calc = CCALC_FADD;
		i->dst = dst;
		i->b = RegOperand(dst);
		Label(end);
		return (RegOperand(dst));
	}
	if (fromFloat) {
		int source = ToReg(x);
		int dst = NewReg();
		if (to->kind != CTYPE_UINT) {
			INST *i = Add(CIR_TO_INT);
			i->dst = dst;
			i->a = RegOperand(source);
			return (Convert(RegOperand(dst), intType, to));
		}
		int other = newLabel();
		int end = newLabel();
		int limit = ToReg(Constant(0x4F000000));		// 2 の 31 乗 
		BranchIf(CCOND_GE, true, RegOperand(source), RegOperand(limit), other);
		INST *i = Add(CIR_TO_INT);
		i->dst = dst;
		i->a = RegOperand(source);
		Jump(end);
		Label(other);
		int rest = NewReg();
		Move(rest, RegOperand(source));
		i = Add(CIR_CALC);
		i->calc = CCALC_FSUB;
		i->dst = rest;
		i->b = RegOperand(limit);
		i = Add(CIR_TO_INT);
		i->dst = dst;
		i->a = RegOperand(rest);
		int top = ToReg(Constant((s32)0x80000000));
		i = Add(CIR_CALC);
		i->calc = CCALC_XOR;
		i->dst = dst;
		i->b = RegOperand(top);
		Label(end);
		return (RegOperand(dst));
	}
	u32 toSize = sizeOf(to);
	u32 fromSize = sizeOf(from);
	bool widen = isInteger(from) && ((fromSize < toSize) ? (isUnsigned(from) || !isUnsigned(to)) : ((fromSize == toSize) && (isUnsigned(from) == isUnsigned(to))));
	if ((toSize == 4) || widen) {
		return (x);
	}
	if (!x.isReg) {
		s32 v = x.value;
		return (Constant((toSize == 1) ? (isUnsigned(to) ? (v & 0xFF) : (signed char)v) : (isUnsigned(to) ? (v & 0xFFFF) : (s16)v)));
	}
	INST *i = Add(CIR_EXTEND);
	i->dst = NewReg();
	i->a = x;
	i->size = toSize;
	i->isSigned = !isUnsigned(to);
	return (RegOperand(i->dst));
}
//--------------------------------------------------------------------------------------------------
// Multiply
// Desc		: 整数の掛け算
// Param	: 左
//			: 右
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Multiply(OPERAND a, OPERAND b)
{
	if (!a.isReg) {
		OPERAND t = a;
		a = b;
		b = t;
	}
	if (!b.isReg) {
		int shift = Log2((u32)b.value);
		if (b.value == 0) {
			return (Constant(0));
		}
		if (shift == 0) {
			return (a);
		}
		if (shift > 0) {
			int t = ToTemp(a);
			INST *i = Add(CIR_CALC);
			i->calc = CCALC_SHL;
			i->dst = t;
			i->b = Constant(shift);
			return (RegOperand(t));
		}
		b = RegOperand(ToReg(b));
	}
	int t = ToTemp(a);
	INST *i = Add(CIR_CALC);
	i->calc = CCALC_MUL;
	i->dst = t;
	i->b = b;
	return (RegOperand(t));
}
//--------------------------------------------------------------------------------------------------
// Calculate
// Desc		: 2つの項の計算
// Param	: 演算
//			: 計算の型
//			: 左
//			: 右
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Calculate(CNodeOp op, const CTYPE *type, OPERAND a, OPERAND b)
{
	bool isUnsignedType = isUnsigned(type);
	if (type->kind == CTYPE_FLOAT) {
		static const CCalc Calcs[] = { CCALC_FADD, CCALC_FSUB, CCALC_FMUL, CCALC_FDIV };
		b = RegOperand(ToReg(b));
		int t = ToTemp(a);
		INST *i = Add(CIR_CALC);
		i->calc = Calcs[op - CNODE_ADD];
		i->dst = t;
		i->b = b;
		return (RegOperand(t));
	}
	CCalc calc = CCALC_ADD;
	switch (op) {
	case CNODE_ADD:
		break;
	case CNODE_SUB:
		if (!b.isReg) {
			b.value = (s32)(0 - (u32)b.value);
		}
		else {
			calc = CCALC_SUB;
		}
		break;
	case CNODE_MUL:
		return (Multiply(a, b));
	case CNODE_DIV:
	case CNODE_MOD: {
		int shift = (isUnsignedType && !b.isReg) ? Log2((u32)b.value) : -1;
		if ((shift >= 0) && (op == CNODE_MOD)) {
			return (RegOperand(CalcImmediate(CCALC_AND, ToReg(a), b.value - 1)));
		}
		if (shift >= 0) {
			calc = CCALC_SHR;
			b = Constant(shift);
		}
		else {
			calc = (op == CNODE_DIV) ? (isUnsignedType ? CCALC_DIVU : CCALC_DIV) : (isUnsignedType ? CCALC_MODU : CCALC_MOD);
			b = RegOperand(ToReg(b));
		}
		break;
	}
	case CNODE_AND:
		calc = CCALC_AND;
		break;
	case CNODE_OR:
		calc = CCALC_OR;
		break;
	case CNODE_XOR:
		calc = CCALC_XOR;
		break;
	case CNODE_SHL:
		calc = CCALC_SHL;
		break;
	default:
		calc = isUnsignedType ? CCALC_SHR : CCALC_SAR;
		break;
	}
	bool isShift = (calc == CCALC_SHL) || (calc == CCALC_SHR) || (calc == CCALC_SAR);
	bool isLogic = (calc == CCALC_AND) || (calc == CCALC_OR) || (calc == CCALC_XOR);
	if (!a.isReg && b.isReg && ((calc == CCALC_ADD) || isLogic)) {
		OPERAND t = a;
		a = b;
		b = t;
	}
	if (!b.isReg) {
		if (isShift) {
			b.value &= 31;
		}
		else if ((calc != CCALC_ADD) || (b.value < -16) || (b.value > 15)) {
			// 0xFFFFxxxx との AND などは、16ビットの定数では書けないので、レジスタに入れる 
			return (RegOperand(CalcImmediate(calc, ToReg(a), b.value)));
		}
		if ((b.value == 0) && (isShift || (calc == CCALC_ADD))) {
			return (a);
		}
	}
	int t = ToTemp(a);
	INST *i = Add(CIR_CALC);
	i->calc = calc;
	i->dst = t;
	i->b = b;
	return (RegOperand(t));
}
//--------------------------------------------------------------------------------------------------
// Truth
// Desc		: 条件を、0 か 1 の値にする
// Param	: 式
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Truth(const NODE *x)
{
	if (IsCompare(x)) {
		const CTYPE *type = x->left->type;
		bool isFloat = (type->kind == CTYPE_FLOAT);
		CCond cond = CondOf(x->op, type);
		OPERAND a = Value(x->left);
		OPERAND b = Value(x->right);
		if (!a.isReg) {
			OPERAND t = a;
			a = b;
			b = t;
			cond = SwapCond(cond);
		}
		a = RegOperand(ToReg(a));
		if (isFloat || (!b.isReg && ((b.value < -16) || (b.value > 15)))) {
			b = RegOperand(ToReg(b));
		}
		int dst = NewReg();
		INST *i = Add(CIR_SET);
		i->dst = dst;
		i->cond = cond;
		i->isFloat = isFloat;
		i->a = a;
		i->b = b;
		return (RegOperand(dst));
	}
	if ((x->op == CNODE_LOGNOT) && (x->left->op != CNODE_LOGAND) && (x->left->op != CNODE_LOGOR)) {
		OPERAND a = RegOperand(ToReg(Value(x->left)));
		int dst = NewReg();
		INST *i = Add(CIR_SET);
		i->dst = dst;
		i->cond = CCOND_EQ;
		i->isFloat = (x->left->type->kind == CTYPE_FLOAT);
		i->a = a;
		i->b = i->isFloat ? RegOperand(CREG_ZERO) : Constant(0);
		return (RegOperand(dst));
	}
	int dst = NewReg();
	int other = newLabel();
	int end = newLabel();
	Branch(x, other, false);
	Move(dst, Constant(1));
	Jump(end);
	Label(other);
	Move(dst, Constant(0));
	Label(end);
	return (RegOperand(dst));
}
//--------------------------------------------------------------------------------------------------
// Branch
// Desc		: 条件が when のとき、ラベルへ飛ぶ
// Param	: 条件
//			: ラベル
//			: 成り立つときに飛ぶなら true
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Branch(const NODE *x, int label, bool when)
{
	if (x->op == CNODE_LOGNOT) {
		Branch(x->left, label, !when);
		return;
	}
	if ((x->op == CNODE_LOGAND) || (x->op == CNODE_LOGOR)) {
		if ((x->op == CNODE_LOGOR) == when) {
			// どちらかで決まれば、すぐに飛ぶ 
			Branch(x->left, label, when);
			Branch(x->right, label, when);
		}
		else {
			int skip = newLabel();
			Branch(x->left, skip, !when);
			Branch(x->right, label, when);
			Label(skip);
		}
		return;
	}
	if ((x->op == CNODE_INT) || (x->op == CNODE_FLOAT)) {
		if (((x->op == CNODE_INT) ? (x->value != 0) : (x->number != 0)) == when) {
			Jump(label);
		}
		return;
	}
	if (x->op == CNODE_COMMA) {
		Effect(x->left);
		Branch(x->right, label, when);
		return;
	}
	if (IsCompare(x)) {
		const CTYPE *type = x->left->type;
		CCond cond = CondOf(x->op, type);
		OPERAND a = Value(x->left);
		OPERAND b = Value(x->right);
		if (!a.isReg) {
			OPERAND t = a;
			a = b;
			b = t;
			cond = SwapCond(cond);
		}
		BranchIf(when ? cond : (CCond)(cond ^ 1), (type->kind == CTYPE_FLOAT), a, b, label);
		return;
	}
	bool isFloat = (x->type->kind == CTYPE_FLOAT);
	BranchIf(when ? CCOND_NE : CCOND_EQ, isFloat, Value(x), isFloat ? RegOperand(CREG_ZERO) : Constant(0), label);
}
//--------------------------------------------------------------------------------------------------
// Conditional
// Desc		: ? :
// Param	: 式
//			: 値を使うなら true
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Conditional(const NODE *x, bool want)
{
	int dst = NewReg();
	int other = newLabel();
	int end = newLabel();
	Branch(x->left, other, false);
	if (want) {
		Move(dst, Value(x->right));
	}
	else {
		Effect(x->right);
	}
	Jump(end);
	Label(other);
	if (want) {
		Move(dst, Value(x->third));
	}
	else {
		Effect(x->third);
	}
	Label(end);
	return (want ? RegOperand(dst) : Constant(0));
}
//--------------------------------------------------------------------------------------------------
// ReadLeft
// Desc		: 代入できる式の、今の値を読む
// Param	: 式
//			: 場所（レジスタの変数なら、使わない）
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::ReadLeft(const NODE *x, const PLACE *place)
{
	const SYMBOL *s = RegisterOf(x);
	if (s != nullptr) {
		if (s->reg >= CREG_SYSTEM) {
			INST *i = Add(CIR_READ_SYSTEM);
			i->dst = NewReg();
			i->value = (u32)(s->reg - CREG_SYSTEM);
			return (RegOperand(i->dst));
		}
		return (RegOperand((s->reg != CREG_NONE) ? s->reg : mHomes[s].reg));
	}
	if ((x->op != CNODE_MEMBER) || (x->bitWidth == 0)) {
		return (RegOperand(Load(x->type, place)));
	}
	// ビットフィールド。4バイトの箱から取り出す 
	int reg = Load(mUnit->types.qualified(mUnit->types.basic(CTYPE_UINT), x->type->qual), place);
	bool isUnsignedField = isUnsigned(x->type);
	if (isUnsignedField && ((x->bitPos + x->bitWidth) == 32)) {
		return (Calculate(CNODE_SHR, mUnit->types.basic(CTYPE_UINT), RegOperand(reg), Constant((s32)x->bitPos)));
	}
	if (isUnsignedField && (x->bitWidth <= 16)) {
		OPERAND v = Calculate(CNODE_SHR, mUnit->types.basic(CTYPE_UINT), RegOperand(reg), Constant((s32)x->bitPos));
		return (Calculate(CNODE_AND, mUnit->types.basic(CTYPE_UINT), v, Constant((s32)((1u << x->bitWidth) - 1))));
	}
	const CTYPE *type = mUnit->types.basic(isUnsignedField ? CTYPE_UINT : CTYPE_INT);
	OPERAND v = Calculate(CNODE_SHL, type, RegOperand(reg), Constant((s32)(32 - x->bitPos - x->bitWidth)));
	return (Calculate(CNODE_SHR, type, v, Constant((s32)(32 - x->bitWidth))));
}
//--------------------------------------------------------------------------------------------------
// WriteLeft
// Desc		: 代入できる式に書く
// Param	: 式
//			: 場所（レジスタの変数なら、使わない）
//			: 値。式の型になっている
//			: 書いたあとの値を使うなら true
// Return	: 書いたあとの値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::WriteLeft(const NODE *x, const PLACE *place, OPERAND value, bool want)
{
	const SYMBOL *s = RegisterOf(x);
	if (s != nullptr) {
		if (s->reg >= CREG_SYSTEM) {
			int reg = ToReg(value);
			INST *i = Add(CIR_WRITE_SYSTEM);
			i->value = (u32)(s->reg - CREG_SYSTEM);
			i->a = RegOperand(reg);
			return (RegOperand(reg));
		}
		int reg = (s->reg != CREG_NONE) ? s->reg : mHomes[s].reg;
		Move(reg, value);
		return (RegOperand(reg));
	}
	if ((x->op != CNODE_MEMBER) || (x->bitWidth == 0)) {
		OPERAND v = RegOperand(ToReg(value));
		Store(x->type, place, v);
		return (value.isReg ? v : value);
	}
	const CTYPE *uintType = mUnit->types.basic(CTYPE_UINT);
	const CTYPE *boxType = mUnit->types.qualified(uintType, x->type->qual);		// volatile を残す
	if (x->bitWidth == 32) {
		OPERAND v = RegOperand(ToReg(value));
		Store(boxType, place, v);
		return (v);
	}
	u32 mask = (1u << x->bitWidth) - 1;
	int old = Load(boxType, place);
	OPERAND bits;
	if (!value.isReg) {
		bits = Constant((s32)(((u32)value.value & mask) << x->bitPos));
	}
	else {
		int copy = NewReg();
		Move(copy, value);
		bits = RegOperand(copy);
		if ((x->bitPos + x->bitWidth) != 32) {
			bits = Calculate(CNODE_AND, uintType, bits, Constant((s32)mask));
		}
		bits = Calculate(CNODE_SHL, uintType, bits, Constant((s32)x->bitPos));
	}
	OPERAND rest = Calculate(CNODE_AND, uintType, RegOperand(old), Constant((s32)~(mask << x->bitPos)));
	if (bits.isReg || (bits.value != 0)) {
		rest = Calculate(CNODE_OR, uintType, rest, bits);
	}
	Store(boxType, place, rest);
	if (!want) {
		return (Constant(0));
	}
	// 値は、入った分だけになる 
	const CTYPE *type = mUnit->types.basic(isUnsigned(x->type) ? CTYPE_UINT : CTYPE_INT);
	int copy = NewReg();
	Move(copy, value);
	OPERAND v = Calculate(CNODE_SHL, type, RegOperand(copy), Constant((s32)(32 - x->bitWidth)));
	return (Calculate(CNODE_SHR, type, v, Constant((s32)(32 - x->bitWidth))));
}
//--------------------------------------------------------------------------------------------------
// Assign
// Desc		: 代入、複合代入、++ と --
// Param	: 式
//			: 値を使うなら true
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Assign(const NODE *x, bool want)
{
	const NODE *left = x->left;
	bool inReg = (RegisterOf(left) != nullptr);
	PLACE place = { CPLACE_NONE, 0, nullptr, 0, 0 };
	if (x->op == CNODE_ASSIGN) {
		// 右に関数の呼び出しがあれば、先に計算する 
		bool first = hasCall(x->right) && !hasCall(left);
		OPERAND v = Constant(0);
		bool isStore = !inReg && ((left->op != CNODE_MEMBER) || (left->bitWidth == 0));
		// メモリーに書くときと、ビットフィールドに入れるときは、切り詰めなくても同じ 
		const NODE *right = ((isStore || !inReg) && !want) ? SkipNarrow(x->right) : x->right;
		if (first) {
			v = Value(right);
		}
		if (!inReg) {
			place = PlaceOf(left);
		}
		if (!first) {
			v = Value(right);
		}
		return (WriteLeft(left, &place, v, want));
	}
	bool first = hasCall(x->right) && !hasCall(left);
	OPERAND right = Constant(0);
	if (first) {
		right = Value(x->right);
	}
	if (!inReg) {
		place = PlaceOf(left);
		if (place.kind == CPLACE_SYMBOL) {
			// 読むのと書くのに、2回使う 
			place = RegPlace(AddressOf(&place), 0);
		}
	}
	if (!first) {
		right = Value(x->right);
	}
	OPERAND old = ReadLeft(left, &place);
	OPERAND before = old;
	bool keep = want && (x->op == CNODE_POSTFIX);
	if (keep) {
		// 読んだレジスタは、計算で書き換わるので、写しておく 
		int copy = NewReg();
		Move(copy, old);
		before = RegOperand(copy);
	}
	bool isAdd = (x->sub == CNODE_ADD) || (x->sub == CNODE_SUB);
	bool isWord = (sizeOf(left->type) == 4) && (left->type->kind != CTYPE_FLOAT) && (x->calcType->kind != CTYPE_FLOAT);
	if (inReg && isAdd && isWord && (old.reg >= CIR_VIRTUAL) && (right.isReg || ((right.value >= -15) && (right.value <= 15)))) {
		// レジスタの変数に、直接足す 
		INST *i = Add(CIR_CALC);
		i->calc = (right.isReg && (x->sub == CNODE_SUB)) ? CCALC_SUB : CCALC_ADD;
		i->dst = old.reg;
		i->b = (!right.isReg && (x->sub == CNODE_SUB)) ? Constant(-right.value) : right;
		return (keep ? before : old);
	}
	OPERAND v = Convert(old, left->type, x->calcType);
	v = Calculate(x->sub, x->calcType, v, right);
	bool narrow = inReg || (want && !keep) || (x->calcType->kind == CTYPE_FLOAT) || (left->type->kind == CTYPE_FLOAT);
	if (narrow) {
		v = Convert(v, x->calcType, left->type);
	}
	v = WriteLeft(left, &place, v, want && !keep);
	return (keep ? before : v);
}
//--------------------------------------------------------------------------------------------------
// Builtin
// Desc		: __INPORTB など
// Param	: 式
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Builtin(const NODE *x)
{
	static const u32 Sizes[] = { 1, 2, 4, 1, 2, 4 };
	bool isOut = (x->value >= CBUILTIN_OUT_B);
	OPERAND data = Constant(0);
	if (isOut) {
		data = RegOperand(ToReg(Value(x->args[1])));
	}
	OPERAND address = Value(x->args[0]);
	PLACE p = address.isReg ? RegPlace(address.reg, 0) : ConstantPlace((u32)address.value);
	int dst = isOut ? -1 : NewReg();
	INST *i = Add(isOut ? CIR_OUT : CIR_IN);
	i->size = Sizes[x->value];
	i->place = p;
	i->dst = dst;
	i->a = data;
	return (isOut ? Constant(0) : RegOperand(dst));
}
//--------------------------------------------------------------------------------------------------
// Call
// Desc		: 関数を呼ぶ
// Param	: 式
// Return	: 値。構造体なら、番地
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Call(const NODE *x)
{
	const CTYPE *type = x->left->type->base;
	size_t count = x->args.size();
	std::vector<ARGUMENT> args(count);
	std::vector<bool> callsBefore(count + 1);
	int regs = 0;
	s32 stack = 0;
	bool onStack = false;
	const NODE *target = x->left;
	bool direct = (target->op == CNODE_ADDRESS) && (target->left->op == CNODE_SYMBOL) && (target->left->symbol->kind == CSYM_FUNCTION);
	callsBefore[0] = !direct && hasCall(target);
	for (size_t i = 0; i < count; i++) {
		ARGUMENT *a = &args[i];
		const CTYPE *t = x->args[i]->type;
		a->type = t;
		a->isRecord = (t->kind == CTYPE_RECORD);
		a->value = Constant(0);
		a->place = { CPLACE_NONE, 0, nullptr, 0, 0 };
		onStack = onStack || a->isRecord || (regs == 4) || (type->variadic && (i >= type->params.size()));
		a->inReg = !onStack;
		a->reg = onStack ? stack : regs;
		if (onStack) {
			stack += (s32)((sizeOf(a->isRecord ? t : mUnit->types.basic(CTYPE_INT)) + 3) & ~3u);
		}
		else {
			regs++;
		}
		callsBefore[i + 1] = callsBefore[i] || hasCall(x->args[i]);
	}
	const CTYPE *intType = mUnit->types.basic(CTYPE_INT);
	for (size_t i = count; i > 0; i--) {
		ARGUMENT *a = &args[i - 1];
		bool later = callsBefore[i - 1];		// これから計算するものの中に、呼び出しがある 
		PLACE out = { CPLACE_OUT, 0, nullptr, 0, a->reg };
		if (a->isRecord) {
			a->place = RecordOf(x->args[i - 1]);
			u32 size = sizeOf(a->type);
			if (later) {
				PLACE copy = FramePlace(size, 4);
				CopyBlock(copy, a->place, size, alignOf(a->type));
				a->place = copy;
			}
			else {
				CopyBlock(out, a->place, size, alignOf(a->type));
				a->isRecord = false;
				a->type = nullptr;
			}
			continue;
		}
		a->value = Value(SkipNarrow(x->args[i - 1]));
		if (!a->inReg && !later) {
			Store(intType, &out, a->value);
			a->type = nullptr;
		}
	}
	int address = 0;
	if (!direct) {
		address = ToReg(Value(target));
	}
	for (size_t i = 0; i < count; i++) {
		ARGUMENT *a = &args[i];
		PLACE out = { CPLACE_OUT, 0, nullptr, 0, a->reg };
		if (a->type == nullptr) {
			continue;
		}
		if (a->isRecord) {
			CopyBlock(out, a->place, sizeOf(a->type), alignOf(a->type));
		}
		else if (!a->inReg) {
			Store(intType, &out, a->value);
		}
	}
	for (size_t i = 0; i < count; i++) {
		if (args[i].inReg) {
			Move(CREG_RA0 + args[i].reg, args[i].value);
		}
	}
	mCode->outSize = (mCode->outSize < (u32)stack) ? (u32)stack : mCode->outSize;
	mCode->hasCall = true;
	INST *i = Add(CIR_CALL);
	if (direct) {
		i->symbol = target->left->symbol;
	}
	else {
		i->a = RegOperand(address);
	}
	if (x->type->kind == CTYPE_VOID) {
		return (Constant(0));
	}
	int reg = NewReg();
	Move(reg, RegOperand(CREG_RG0));
	return (RegOperand(reg));
}
//--------------------------------------------------------------------------------------------------
// Value
// Desc		: 式の値を計算する
// Param	: 式（構造体と void でないもの）
// Return	: 値
//--------------------------------------------------------------------------------------------------
OPERAND Generator::Value(const NODE *x)
{
	switch (x->op) {
	case CNODE_INT:
		return (Constant((s32)x->value));
	case CNODE_FLOAT:
		return (Constant((s32)FloatBits(x->number)));
	case CNODE_SYMBOL:
	case CNODE_DEREF:
	case CNODE_MEMBER: {
		PLACE p = { CPLACE_NONE, 0, nullptr, 0, 0 };
		if (RegisterOf(x) == nullptr) {
			p = PlaceOf(x);
		}
		return (ReadLeft(x, &p));
	}
	case CNODE_ADDRESS: {
		PLACE p = ((x->left->type->kind == CTYPE_RECORD) && (x->left->op != CNODE_SYMBOL)) ? RecordOf(x->left) : PlaceOf(x->left);
		return (RegOperand(AddressOf(&p)));
	}
	case CNODE_CAST: {
		if (x->type->kind == CTYPE_VOID) {
			Effect(x->left);
			return (Constant(0));
		}
		return (Convert(Value(x->left), x->left->type, x->type));
	}
	case CNODE_NEG: {
		if (x->type->kind == CTYPE_FLOAT) {
			int top = ToReg(Constant((s32)0x80000000));
			int t = ToTemp(Value(x->left));
			INST *i = Add(CIR_CALC);
			i->calc = CCALC_XOR;
			i->dst = t;
			i->b = RegOperand(top);
			return (RegOperand(t));
		}
		OPERAND v = Value(x->left);
		if (!v.isReg) {
			return (Constant((s32)(0 - (u32)v.value)));
		}
		int t = NewReg();
		Move(t, Constant(0));
		INST *i = Add(CIR_CALC);
		i->calc = CCALC_SUB;
		i->dst = t;
		i->b = v;
		return (RegOperand(t));
	}
	case CNODE_NOT: {
		int source = ToReg(Value(x->left));
		INST *i = Add(CIR_CALC);
		i->calc = CCALC_NOT;
		i->dst = NewReg();
		i->b = RegOperand(source);
		return (RegOperand(i->dst));
	}
	case CNODE_LOGNOT:
	case CNODE_LOGAND:
	case CNODE_LOGOR:
	case CNODE_EQ:
	case CNODE_NE:
	case CNODE_LT:
	case CNODE_GT:
	case CNODE_LE:
	case CNODE_GE:
		return (Truth(x));
	case CNODE_COND:
		return (Conditional(x, true));
	case CNODE_COMMA:
		Effect(x->left);
		return (Value(x->right));
	case CNODE_ASSIGN:
	case CNODE_ASSIGNOP:
	case CNODE_POSTFIX:
		return (Assign(x, true));
	case CNODE_CALL: {
		OPERAND v = Call(x);
		if (isInteger(x->type) && (sizeOf(x->type) < 4)) {
			v = Convert(v, mUnit->types.basic(CTYPE_INT), x->type);
		}
		return (v);
	}
	case CNODE_BUILTIN:
		return (Builtin(x));
	default:
		break;
	}
	OPERAND a = Value(x->left);
	OPERAND b = Value(x->right);
	return (Calculate(x->op, x->type, a, b));
}
//--------------------------------------------------------------------------------------------------
// Effect
// Desc		: 式を計算して、値は捨てる
// Param	: 式
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Generator::Effect(const NODE *x)
{
	switch (x->op) {
	case CNODE_INT:
	case CNODE_FLOAT:
	case CNODE_ERROR:
		return;
	case CNODE_ASSIGN:
		if (x->type->kind == CTYPE_RECORD) {
			RecordOf(x);
			return;
		}
		Assign(x, false);
		return;
	case CNODE_ASSIGNOP:
	case CNODE_POSTFIX:
		Assign(x, false);
		return;
	case CNODE_CALL:
		Call(x);
		return;
	case CNODE_COND:
		Conditional(x, false);
		return;
	case CNODE_COMMA:
		Effect(x->left);
		Effect(x->right);
		return;
	case CNODE_LOGAND:
	case CNODE_LOGOR: {
		int end = newLabel();
		Branch(x->left, end, (x->op == CNODE_LOGOR));
		Effect(x->right);
		Label(end);
		return;
	}
	case CNODE_BUILTIN:
		Builtin(x);
		return;
	case CNODE_SYMBOL:
	case CNODE_DEREF:
	case CNODE_MEMBER:
		if (((x->type->qual & CQUAL_VOLATILE) != 0) && isScalar(x->type)) {
			// volatile は、読むことにも意味がある 
			Value(x);
			return;
		}
		break;
	default:
		break;
	}
	if ((x->op != CNODE_SYMBOL) && (x->left != nullptr)) {
		Effect(x->left);
	}
	if (x->right != nullptr) {
		Effect(x->right);
	}
}

}	// c
}	// c62dev
