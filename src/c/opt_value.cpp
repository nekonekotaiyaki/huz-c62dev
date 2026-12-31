//--------------------------------------------------------------------------------------------------
// File		: opt_value.cpp
// Desc		: huzc の最適化のうち、値をまとめるところ
//
// 【方法】 命令を順に見て、レジスタごとに「値の番号」を付ける。同じ計算をした結果には、同じ番号を付ける
//   同じ番号の値が、別のレジスタに残っていれば、計算の代わりに、それを使う
//   覚えておくのは、合流（ラベル）が来るまで。関数の呼び出しでも、レジスタに残すと高くつくので、忘れる
//--------------------------------------------------------------------------------------------------
#include "opt.h"
#include <map>
#include "flow.h"

namespace c62dev {
namespace c {

// 値の番号ごとに、分かっていること
struct VALUE {
	bool	isConst;
	s32		number;			// 定数の値
	int		base;			// base の値に add を足したもの。なければ -1
	s32		add;
	u32		size;			// この大きさの整数に入る。分からなければ 4
	bool	isSigned;
	std::vector<int>	holders;	// この値が入っている、仮のレジスタ。古い順
};

// メモリーに入っている値
struct MEMORY {
	PLACE	place;
	int		base;			// place.reg の値の番号
	u32		size;
	bool	isSigned;
	int		value;
};

typedef std::vector<s64>	KEY;		// 計算の種類と、項の値の番号

class Combiner {
public:
	Combiner(CODE *code);
	virtual ~Combiner();

	void run();

private:
	void Reset();
	void Forget();
	int NewValue();
	int ConstValue(s32 number);
	int ValueOf(int reg);
	int ValueOf(const OPERAND *x);
	void Define(int reg, int value);
	int Holder(int value) const;
	int Better(int reg);
	void UseReg(OPERAND *x);
	void UsePlace(PLACE *p);
	bool ReplaceBy(INST *inst, int value);
	void Result(INST *inst, int value);
	void Expression(INST *inst, const KEY *key);
	bool MayOverlap(const MEMORY *m, const PLACE *p, int base, u32 size) const;
	void Inst(INST *inst);
	void Calc(INST *inst);
	void Load(INST *inst);
	void Store(INST *inst);

	CODE				*mCode;
	std::vector<INST>	mOut;
	const BITS			*mLive;			// 今のかたまりの終わりで、まだ使う値
	std::vector<VALUE>	mValues;
	std::map<int, int>	mRegs;			// 仮のレジスタ → 値の番号
	std::map<s32, int>	mConsts;
	std::map<KEY, int>	mKeys;
	std::vector<MEMORY>	mMemory;
};

//--------------------------------------------------------------------------------------------------
// IsImm5
// Desc		: 命令の5ビットの定数に入るか
// Param	: 値
// Return	: 入るなら true
//--------------------------------------------------------------------------------------------------
static bool IsImm5(s32 value)
{
	return ((value >= -16) && (value <= 15));
}
//--------------------------------------------------------------------------------------------------
// IsImm16
// Desc		: 命令の16ビットの定数に入るか
// Param	: 値
// Return	: 入るなら true
//--------------------------------------------------------------------------------------------------
static bool IsImm16(s32 value)
{
	return ((value >= -32768) && (value <= 32767));
}
//--------------------------------------------------------------------------------------------------
// IsShift
// Desc		: シフトか
// Param	: 計算
// Return	: シフトなら true
//--------------------------------------------------------------------------------------------------
static bool IsShift(CCalc calc)
{
	return ((calc == CCALC_SHL) || (calc == CCALC_SHR) || (calc == CCALC_SAR));
}
//--------------------------------------------------------------------------------------------------
// IsLogic
// Desc		: ビットごとの計算か
// Param	: 計算
// Return	: AND、OR、XOR なら true
//--------------------------------------------------------------------------------------------------
static bool IsLogic(CCalc calc)
{
	return ((calc == CCALC_AND) || (calc == CCALC_OR) || (calc == CCALC_XOR));
}
//--------------------------------------------------------------------------------------------------
// Fold
// Desc		: 定数どうしの計算をする
// Param	: 計算
//			: 左
//			: 右
//			: 結果の格納先
// Return	: できたら true
//--------------------------------------------------------------------------------------------------
static bool Fold(CCalc calc, s32 a, s32 b, s32 *out)
{
	u32 x = (u32)a;
	u32 y = (u32)b;
	u32 n = y & 31;
	switch (calc) {
	case CCALC_ADD:	x += y;			break;
	case CCALC_SUB:	x -= y;			break;
	case CCALC_MUL:	x *= y;			break;
	case CCALC_AND:	x &= y;			break;
	case CCALC_OR:	x |= y;			break;
	case CCALC_XOR:	x ^= y;			break;
	case CCALC_SHL:	x <<= n;		break;
	case CCALC_SHR:	x >>= n;		break;
	case CCALC_SAR:	x = (u32)((s64)a >> n);	break;
	case CCALC_NOT:	x = ~y;			break;
	default:
		return (false);
	}
	*out = (s32)x;
	return (true);
}

//--------------------------------------------------------------------------------------------------
// Combiner
// Desc		: コンストラクタ
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
Combiner::Combiner(CODE *code)
{
	// 破棄しちゃダメ
	mCode = code;
	mLive = nullptr;
}
//--------------------------------------------------------------------------------------------------
// ~Combiner
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
Combiner::~Combiner()
{
}
//--------------------------------------------------------------------------------------------------
// run
// Desc		: 関数の全部の命令を見る
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::run()
{
	std::vector<BLOCK> blocks;
	makeBlocks(mCode, &blocks);
	findLive(mCode, &blocks);
	Reset();
	for (size_t k = 0; k < blocks.size(); k++) {
		mLive = &blocks[k].liveOut;
		for (size_t i = blocks[k].first; i <= blocks[k].last; i++) {
			INST inst = mCode->insts[i];
			Inst(&inst);
		}
	}
	mCode->insts.swap(mOut);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// Reset
// Desc		: 全部忘れる
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Reset()
{
	mValues.clear();
	mRegs.clear();
	mConsts.clear();
	mKeys.clear();
	mMemory.clear();
}
//--------------------------------------------------------------------------------------------------
// Forget
// Desc		: 関数の呼び出しで、使い回しをやめる。レジスタの値が何かは、覚えておく
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Forget()
{
	mKeys.clear();
	mMemory.clear();
	for (size_t i = 0; i < mValues.size(); i++) {
		mValues[i].holders.clear();
	}
}
//--------------------------------------------------------------------------------------------------
// NewValue
// Desc		: 新しい値の番号を作る
// Param	: なし
// Return	: 番号
//--------------------------------------------------------------------------------------------------
int Combiner::NewValue()
{
	VALUE v;
	v.isConst = false;
	v.number = 0;
	v.base = -1;
	v.add = 0;
	v.size = 4;
	v.isSigned = false;
	mValues.push_back(v);
	return ((int)mValues.size() - 1);
}
//--------------------------------------------------------------------------------------------------
// ConstValue
// Desc		: 定数の、値の番号
// Param	: 定数
// Return	: 番号
//--------------------------------------------------------------------------------------------------
int Combiner::ConstValue(s32 number)
{
	std::map<s32, int>::const_iterator it = mConsts.find(number);
	if (it != mConsts.end()) {
		return (it->second);
	}
	int v = NewValue();
	mValues[v].isConst = true;
	mValues[v].number = number;
	mConsts[number] = v;
	return (v);
}
//--------------------------------------------------------------------------------------------------
// ValueOf
// Desc		: レジスタに入っている値の番号。本物のレジスタは、いつ変わるか分からないので、毎回違う値とみなす
// Param	: レジスタ
// Return	: 番号
//--------------------------------------------------------------------------------------------------
int Combiner::ValueOf(int reg)
{
	if (reg == CREG_ZERO) {
		return (ConstValue(0));
	}
	if (reg < CIR_VIRTUAL) {
		return (NewValue());
	}
	std::map<int, int>::const_iterator it = mRegs.find(reg);
	if (it != mRegs.end()) {
		return (it->second);
	}
	int v = NewValue();
	mRegs[reg] = v;
	mValues[v].holders.push_back(reg);
	return (v);
}
//--------------------------------------------------------------------------------------------------
// ValueOf
// Desc		: オペランドの値の番号
// Param	: オペランド
// Return	: 番号
//--------------------------------------------------------------------------------------------------
int Combiner::ValueOf(const OPERAND *x)
{
	return (x->isReg ? ValueOf(x->reg) : ConstValue(x->value));
}
//--------------------------------------------------------------------------------------------------
// Define
// Desc		: レジスタに、値が入ったことを覚える
// Param	: レジスタ
//			: 値の番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Define(int reg, int value)
{
	if (reg < CIR_VIRTUAL) {
		return;
	}
	std::map<int, int>::const_iterator it = mRegs.find(reg);
	if (it != mRegs.end()) {
		std::vector<int> *h = &mValues[it->second].holders;
		for (size_t i = 0; i < h->size(); i++) {
			if ((*h)[i] == reg) {
				h->erase(h->begin() + (long)i);
				break;
			}
		}
	}
	mRegs[reg] = value;
	mValues[value].holders.push_back(reg);
}
//--------------------------------------------------------------------------------------------------
// Holder
// Desc		: その値が入っているレジスタ
// Param	: 値の番号
// Return	: レジスタ。なければ -1
//--------------------------------------------------------------------------------------------------
int Combiner::Holder(int value) const
{
	return (mValues[value].holders.empty() ? -1 : mValues[value].holders[0]);
}
//--------------------------------------------------------------------------------------------------
// Better
// Desc		: 同じ値の入っている、もっと前からあるレジスタを探す。写しを減らすため
// Param	: レジスタ
// Return	: レジスタ
//--------------------------------------------------------------------------------------------------
int Combiner::Better(int reg)
{
	if ((reg < CIR_VIRTUAL) || isLive(mLive, reg)) {
		// あとでも使うものは、置き換えても減らない
		return (reg);
	}
	int h = Holder(ValueOf(reg));
	return ((h >= 0) ? h : reg);
}
//--------------------------------------------------------------------------------------------------
// UseReg
// Desc		: 読むオペランドを、よいものに替える。値が 0 と分かっていれば、zero にする
// Param	: オペランド
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::UseReg(OPERAND *x)
{
	if (!x->isReg || (x->reg < CIR_VIRTUAL)) {
		return;
	}
	const VALUE *v = &mValues[ValueOf(x->reg)];
	x->reg = (v->isConst && (v->number == 0)) ? CREG_ZERO : Better(x->reg);
}
//--------------------------------------------------------------------------------------------------
// UsePlace
// Desc		: 読み書きする場所の、レジスタを、よいものに替える
// Param	: 場所
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::UsePlace(PLACE *p)
{
	if (((p->kind != CPLACE_REG) && (p->kind != CPLACE_LOW)) || (p->reg < CIR_VIRTUAL)) {
		return;
	}
	int v = ValueOf(p->reg);
	int base = mValues[v].base;
	if ((p->kind == CPLACE_REG) && (base >= 0)) {
		// 定数を足したレジスタなら、足す前のレジスタと、ディスプレースメントにする
		s64 offset = (s64)p->offset + mValues[v].add;
		int h = Holder(base);
		if ((h >= 0) && IsImm16((s32)offset) && (offset == (s32)offset)) {
			p->reg = h;
			p->offset = (s32)offset;
			return;
		}
	}
	p->reg = Better(p->reg);
}
//--------------------------------------------------------------------------------------------------
// ReplaceBy
// Desc		: 命令の結果と同じ値が、もうレジスタにあれば、写すだけにする
// Param	: 命令
//			: 値の番号
// Return	: 写すだけにしたら true
//--------------------------------------------------------------------------------------------------
bool Combiner::ReplaceBy(INST *inst, int value)
{
	int h = Holder(value);
	const VALUE *v = &mValues[value];
	if ((h < 0) && !v->isConst) {
		return (false);
	}
	INST move = emptyInst(CIR_MOVE);
	move.dst = inst->dst;
	// 1命令で入る定数は、写すより、そのまま入れたほうがよい（元のレジスタを、早く空けられる）
	bool isEasy = v->isConst && (IsImm16(v->number) || ((v->number & 0xFFFF) == 0));
	if (isEasy || (h < 0)) {
		move.a.value = v->number;
	}
	else {
		move.a.isReg = true;
		move.a.reg = h;
	}
	*inst = move;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Result
// Desc		: 命令の結果の、値の番号が決まった。同じ値が、もうあれば、写すだけにして、足す
// Param	: 命令
//			: 値の番号
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Result(INST *inst, int value)
{
	std::map<int, int>::const_iterator it = mRegs.find(inst->dst);
	if ((inst->dst >= CIR_VIRTUAL) && (it != mRegs.end()) && (it->second == value)) {
		return;				// もう入っている
	}
	ReplaceBy(inst, value);
	mOut.push_back(*inst);
	Define(inst->dst, value);
}
//--------------------------------------------------------------------------------------------------
// Expression
// Desc		: 計算の命令を足す。同じ計算をしていれば、その値にする
// Param	: 命令
//			: 計算の種類と、項
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Expression(INST *inst, const KEY *key)
{
	std::map<KEY, int>::const_iterator it = mKeys.find(*key);
	if (it != mKeys.end()) {
		Result(inst, it->second);
		return;
	}
	int v = NewValue();
	mKeys[*key] = v;
	Result(inst, v);
}
//--------------------------------------------------------------------------------------------------
// MayOverlap
// Desc		: 2つの場所が、重なるかもしれないか
// Param	: 覚えている場所
//			: 場所
//			: その place.reg の値の番号
//			: 大きさ
// Return	: 重ならないと分かれば false
//--------------------------------------------------------------------------------------------------
bool Combiner::MayOverlap(const MEMORY *m, const PLACE *p, int base, u32 size) const
{
	const PLACE *q = &m->place;
	bool isSymbol = (p->kind == CPLACE_LOW) || (p->kind == CPLACE_NEAR) || (p->kind == CPLACE_ZERO);
	bool isSymbolToo = (q->kind == CPLACE_LOW) || (q->kind == CPLACE_NEAR) || (q->kind == CPLACE_ZERO);
	if ((p->kind == CPLACE_REG) || (q->kind == CPLACE_REG)) {
		if ((p->kind != q->kind) || (base != m->base)) {
			return (true);
		}
	}
	else if (isSymbol != isSymbolToo) {
		return (false);			// 関数の外の変数と、スタック
	}
	else if (isSymbol ? (p->symbol != q->symbol) : ((p->kind != q->kind) || ((p->kind == CPLACE_FRAME) && (p->slot != q->slot)))) {
		return (false);
	}
	return (((s64)p->offset < (s64)q->offset + m->size) && ((s64)q->offset < (s64)p->offset + size));
}
//--------------------------------------------------------------------------------------------------
// Load
// Desc		: メモリーを読む
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Load(INST *inst)
{
	UsePlace(&inst->place);
	bool hasReg = (inst->place.kind == CPLACE_REG);
	int base = hasReg ? ValueOf(inst->place.reg) : -1;
	if (inst->isVolatile || (hasReg && mValues[base].isConst)) {
		// 番地が定数の場所は、I/O かもしれない
		inst->isVolatile = true;
		mOut.push_back(*inst);
		Define(inst->dst, NewValue());
		return;
	}
	for (size_t i = 0; i < mMemory.size(); i++) {
		const MEMORY *m = &mMemory[i];
		if ((m->size == inst->size) && ((m->size == 4) || (m->isSigned == inst->isSigned)) && (m->place.kind == inst->place.kind) &&
			(m->place.symbol == inst->place.symbol) && (m->place.slot == inst->place.slot) && (m->place.offset == inst->place.offset) && (m->base == base)) {
			int v = m->value;
			Result(inst, v);
			return;
		}
	}
	int v = NewValue();
	mValues[v].size = inst->size;
	mValues[v].isSigned = inst->isSigned;
	MEMORY m = { inst->place, base, inst->size, inst->isSigned, v };
	mMemory.push_back(m);
	mOut.push_back(*inst);
	Define(inst->dst, v);
}
//--------------------------------------------------------------------------------------------------
// Store
// Desc		: メモリーに書く
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Store(INST *inst)
{
	UseReg(&inst->a);
	UsePlace(&inst->place);
	bool hasReg = (inst->place.kind == CPLACE_REG);
	int base = hasReg ? ValueOf(inst->place.reg) : -1;
	size_t n = 0;
	for (size_t i = 0; i < mMemory.size(); i++) {
		if (!MayOverlap(&mMemory[i], &inst->place, base, inst->size)) {
			mMemory[n++] = mMemory[i];
		}
	}
	mMemory.resize(n);
	inst->isVolatile = inst->isVolatile || (hasReg && mValues[base].isConst);
	if (!inst->isVolatile && (inst->size == 4)) {
		MEMORY m = { inst->place, base, 4, false, ValueOf(&inst->a) };
		mMemory.push_back(m);
	}
	mOut.push_back(*inst);
}
//--------------------------------------------------------------------------------------------------
// Calc
// Desc		: dst = dst calc b と、dst = a calc b
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Calc(INST *inst)
{
	bool isThree = (inst->op == CIR_CALC3);
	bool isUnary = (inst->calc == CCALC_NOT);
	OPERAND left = inst->a;
	if (!isThree) {
		left.isReg = true;
		left.reg = inst->dst;
	}
	int x = isUnary ? ConstValue(0) : ValueOf(&left);
	int y = ValueOf(&inst->b);
	bool isConst = mValues[y].isConst;
	s32 number = mValues[y].number;
	s32 folded;
	if (mValues[x].isConst && isConst && Fold(inst->calc, mValues[x].number, number, &folded)) {
		Result(inst, ConstValue(folded));
		return;
	}
	bool isSwap = (inst->calc == CCALC_ADD) || (inst->calc == CCALC_MUL) || IsLogic(inst->calc);
	if (!isThree && isSwap && mValues[x].isConst && !isConst && inst->b.isReg && (inst->b.reg >= CIR_VIRTUAL) && (inst->b.reg != inst->dst)) {
		// 定数を右にする
		INST move = emptyInst(CIR_MOVE);
		move.dst = inst->dst;
		move.a = inst->b;
		s32 value = mValues[x].number;
		Inst(&move);
		inst->b.isReg = false;
		inst->b.value = value;
		Calc(inst);
		return;
	}
	if (!isThree && isConst) {
		if ((inst->calc == CCALC_SUB) && IsImm16((s32)(0 - (u32)number))) {
			inst->calc = CCALC_ADD;
			number = (s32)(0 - (u32)number);
			y = ConstValue(number);
		}
		bool isAdd = (inst->calc == CCALC_ADD);
		bool isMulDiv = (inst->calc >= CCALC_MUL) && (inst->calc <= CCALC_MODU);
		if (IsShift(inst->calc)) {
			number &= 31;
			y = ConstValue(number);
		}
		if ((number == 0) && (isAdd || IsShift(inst->calc) || (inst->calc == CCALC_OR) || (inst->calc == CCALC_XOR))) {
			return;				// 変わらない
		}
		if (IsShift(inst->calc) || (isAdd && IsImm5(number)) || (isMulDiv && (number != 0))) {
			inst->b.isReg = false;
			inst->b.value = number;
		}
		else if (isAdd ? IsImm16(number) : (IsLogic(inst->calc) && (number >= 0) && (number <= 0xFFFF))) {
			inst->op = CIR_CALC3;
			inst->a = left;
			inst->b.isReg = false;
			inst->b.value = number;
			isThree = true;
		}
		else if (!inst->b.isReg) {
			// 命令に入らない定数（上で左右を入れ替えたとき）
			INST move = emptyInst(CIR_MOVE);
			move.dst = mCode->nextReg++;
			move.a.value = number;
			Inst(&move);
			inst->b.isReg = true;
			inst->b.reg = move.dst;
		}
	}
	if (isThree) {
		UseReg(&inst->a);
	}
	UseReg(&inst->b);
	KEY key;
	if ((inst->calc == CCALC_AND) && isConst && (number >= 0) && !mValues[x].isSigned && (((mValues[x].size == 1) && ((number & 0xFF) == 0xFF)) || ((mValues[x].size == 2) && ((number & 0xFFFF) == 0xFFFF)))) {
		Result(inst, x);		// もう切り詰めてある
		return;
	}
	key.push_back(inst->calc);
	bool isFloat = (inst->calc >= CCALC_FADD);
	key.push_back((isSwap && !isFloat && (y < x)) ? y : x);
	key.push_back((isSwap && !isFloat && (y < x)) ? x : y);
	int base = x;
	s32 add = number;
	if ((inst->calc == CCALC_ADD) && isConst && (mValues[x].base >= 0)) {
		// 足した数に、また足す
		base = mValues[x].base;
		add = (s32)((u32)mValues[x].add + (u32)number);
		key[1] = ConstValue(add) < base ? ConstValue(add) : base;
		key[2] = ConstValue(add) < base ? base : ConstValue(add);
		if (add == 0) {
			Result(inst, base);
			return;
		}
	}
	bool isNew = (mKeys.count(key) == 0);
	Expression(inst, &key);
	if (isNew && (inst->calc == CCALC_ADD) && isConst) {
		VALUE *v = &mValues[mKeys[key]];
		v->base = base;
		v->add = add;
	}
}
//--------------------------------------------------------------------------------------------------
// Inst
// Desc		: 命令を1つ見る
// Param	: 命令
// Return	: なし
//--------------------------------------------------------------------------------------------------
void Combiner::Inst(INST *inst)
{
	KEY key;
	switch (inst->op) {
	case CIR_LABEL:
		Reset();
		mOut.push_back(*inst);
		return;
	case CIR_ASM:
		Reset();
		mOut.push_back(*inst);
		return;
	case CIR_MOVE: {
		if (inst->a.isReg && (inst->a.reg < CIR_VIRTUAL) && (inst->a.reg != CREG_ZERO)) {
			mOut.push_back(*inst);
			Define(inst->dst, NewValue());
			return;
		}
		int v = ValueOf(&inst->a);
		UseReg(&inst->a);
		if (inst->dst < CIR_VIRTUAL) {
			ReplaceBy(inst, v);
			mOut.push_back(*inst);
			return;
		}
		Result(inst, v);
		return;
	}
	case CIR_ADDRESS:
		UsePlace(&inst->place);
		key.push_back(100);
		if (inst->place.kind == CPLACE_REG) {
			// レジスタに定数を足すのと同じ
			if (inst->place.offset == 0) {
				Result(inst, ValueOf(inst->place.reg));
				return;
			}
			if (IsImm16(inst->place.offset)) {
				INST add = emptyInst(CIR_CALC3);
				add.dst = inst->dst;
				add.a.isReg = true;
				add.a.reg = inst->place.reg;
				add.b.value = inst->place.offset;
				Calc(&add);
				return;
			}
			key.push_back(ValueOf(inst->place.reg));
		}
		key.push_back(inst->place.kind);
		key.push_back((s64)(size_t)inst->place.symbol);
		key.push_back(inst->place.slot);
		key.push_back(inst->place.offset);
		Expression(inst, &key);
		return;
	case CIR_HIGH:
		key.push_back(101);
		key.push_back((s64)(size_t)inst->place.symbol);
		key.push_back(inst->place.offset);
		Expression(inst, &key);
		return;
	case CIR_LOAD:
		Load(inst);
		return;
	case CIR_STORE:
		Store(inst);
		return;
	case CIR_CALC:
	case CIR_CALC3:
		Calc(inst);
		return;
	case CIR_EXTEND: {
		int x = ValueOf(&inst->a);
		const VALUE *v = &mValues[x];
		if (v->isConst) {
			s32 n = v->number;
			n = (inst->size == 1) ? (inst->isSigned ? (s32)(signed char)n : (n & 0xFF)) : (inst->isSigned ? (s32)(s16)n : (n & 0xFFFF));
			Result(inst, ConstValue(n));
			return;
		}
		if ((v->size < 4) && ((v->isSigned == inst->isSigned) ? (v->size <= inst->size) : (!v->isSigned && (v->size < inst->size)))) {
			Result(inst, x);		// もう入る大きさになっている
			return;
		}
		UseReg(&inst->a);
		key.push_back(102);
		key.push_back(x);
		key.push_back(inst->size);
		key.push_back(inst->isSigned);
		u32 size = inst->size;
		bool isSigned = inst->isSigned;
		Expression(inst, &key);
		mValues[mKeys[key]].size = size;
		mValues[mKeys[key]].isSigned = isSigned;
		return;
	}
	case CIR_TO_FLOAT:
	case CIR_TO_INT:
		key.push_back(103 + (inst->op == CIR_TO_INT));
		key.push_back(ValueOf(&inst->a));
		UseReg(&inst->a);
		Expression(inst, &key);
		return;
	case CIR_BRANCH:
	case CIR_SET: {
		if (inst->b.isReg && !inst->isFloat) {
			const VALUE *v = &mValues[ValueOf(&inst->b)];
			if (v->isConst && IsImm5(v->number)) {
				inst->b.isReg = false;
				inst->b.value = v->number;
			}
		}
		UseReg(&inst->a);
		UseReg(&inst->b);
		break;
	}
	case CIR_CALL:
		UseReg(&inst->a);
		mOut.push_back(*inst);
		Forget();
		return;
	case CIR_IN:
	case CIR_OUT:
		UsePlace(&inst->place);
		UseReg(&inst->a);
		break;
	case CIR_WRITE_SYSTEM:
		UseReg(&inst->a);
		break;
	default:
		break;
	}
	mOut.push_back(*inst);
	if (inst->dst >= CIR_VIRTUAL) {
		Define(inst->dst, NewValue());
	}
}

//--------------------------------------------------------------------------------------------------
// combineValues
// Desc		: 値をまとめる
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void combineValues(CODE *code)
{
	Combiner c(code);
	c.run();
}

}	// c
}	// c62dev
