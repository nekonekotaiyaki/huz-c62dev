//--------------------------------------------------------------------------------------------------
// File		: opt_reduce.cpp
// Desc		: huzc の最適化のうち、定数の掛け算と割り算
//--------------------------------------------------------------------------------------------------
#include "opt.h"

namespace c62dev {
namespace c {

// 掛け算を分けた1段。t = (t << shift) ± (掛けられる数か、その段の前の t)
struct FACTOR {
	int		shift;
	bool	isSub;
	bool	isSelf;		// 前の t を足し引きする
};

static void Calc(std::vector<INST> *out, CCalc calc, int dst, OPERAND b);

//--------------------------------------------------------------------------------------------------
// Reg
// Desc		: レジスタのオペランド
// Param	: 番号
// Return	: オペランド
//--------------------------------------------------------------------------------------------------
static OPERAND Reg(int reg)
{
	OPERAND x = { true, reg, 0 };
	return (x);
}
//--------------------------------------------------------------------------------------------------
// Number
// Desc		: 定数のオペランド
// Param	: 値
// Return	: オペランド
//--------------------------------------------------------------------------------------------------
static OPERAND Number(s32 value)
{
	OPERAND x = { false, 0, value };
	return (x);
}
//--------------------------------------------------------------------------------------------------
// Move
// Desc		: レジスタに入れる命令を足す
// Param	: 格納先
//			: 入れるレジスタ
//			: 値
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Move(std::vector<INST> *out, int dst, OPERAND a)
{
	INST i = emptyInst(CIR_MOVE);
	i.dst = dst;
	i.a = a;
	out->push_back(i);
}
//--------------------------------------------------------------------------------------------------
// Calc
// Desc		: 計算の命令を足す
// Param	: 格納先
//			: 計算
//			: レジスタ
//			: 右の項
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void Calc(std::vector<INST> *out, CCalc calc, int dst, OPERAND b)
{
	INST i = emptyInst(CIR_CALC);
	i.calc = calc;
	i.dst = dst;
	i.b = b;
	out->push_back(i);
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
// FindNear
// Desc		: 2 のべき乗に 1 を足したか、引いた数か
// Param	: 値（3 以上の奇数）
//			: 1段の格納先
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool FindNear(u32 value, FACTOR *f)
{
	f->isSelf = false;
	f->isSub = false;
	f->shift = Log2(value - 1);
	if (f->shift < 0) {
		f->isSub = true;
		f->shift = Log2(value + 1);
	}
	return (f->shift > 0);
}
//--------------------------------------------------------------------------------------------------
// Factorize
// Desc		: 奇数の掛け算を、シフトと足し引きの、2段までに分ける
// Param	: 掛ける数（奇数）
//			: 段の格納先
// Return	: 分けられたら true
//--------------------------------------------------------------------------------------------------
static bool Factorize(u32 value, std::vector<FACTOR> *factors)
{
	FACTOR first;
	FACTOR second;
	factors->clear();
	if (value == 1) {
		return (true);
	}
	if (FindNear(value, &first)) {
		factors->push_back(first);
		return (true);
	}
	// (2^n ± 1) を何倍かして、掛けられる数を足し引きしたもの
	for (int i = 0; i < 2; i++) {
		u32 rest = (i == 0) ? (value - 1) : (value + 1);
		second.shift = 0;
		second.isSub = (i != 0);
		second.isSelf = false;
		while ((rest != 0) && ((rest & 1) == 0)) {
			rest >>= 1;
			second.shift++;
		}
		if ((rest >= 3) && FindNear(rest, &first)) {
			factors->push_back(first);
			factors->push_back(second);
			return (true);
		}
	}
	// (2^n ± 1) と (2^m ± 1) の積
	for (int n = 2; n < 31; n++) {
		for (int i = 0; i < 2; i++) {
			u32 p = (i == 0) ? ((1u << n) + 1) : ((1u << n) - 1);
			if (((value % p) == 0) && ((value / p) >= 3) && FindNear(value / p, &first)) {
				second.shift = n;
				second.isSub = (i != 0);
				second.isSelf = true;
				factors->push_back(first);
				factors->push_back(second);
				return (true);
			}
		}
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// Multiply
// Desc		: 定数の掛け算を、シフトと足し引きにする。dst は、掛けられる数で、結果も入る
// Param	: 関数
//			: 格納先
//			: レジスタ
//			: 掛ける数
// Return	: できたら true。false なら、何も足していない
//--------------------------------------------------------------------------------------------------
static bool Multiply(CODE *code, std::vector<INST> *out, int dst, u32 value)
{
	bool isNegative = (value > 0x80000000u);
	u32 rest = isNegative ? (0 - value) : value;
	if (rest == 0) {
		Move(out, dst, Number(0));
		return (true);
	}
	int shift = 0;
	while ((rest & 1) == 0) {
		rest >>= 1;
		shift++;
	}
	std::vector<FACTOR> factors;
	if (!Factorize(rest, &factors)) {
		return (false);
	}
	int source = code->nextReg++;
	Move(out, source, Reg(dst));
	for (size_t i = 0; i < factors.size(); i++) {
		const FACTOR *f = &factors[i];
		int other = source;
		if (f->isSelf) {
			other = code->nextReg++;
			Move(out, other, Reg(dst));
		}
		Calc(out, CCALC_SHL, dst, Number(f->shift));
		Calc(out, f->isSub ? CCALC_SUB : CCALC_ADD, dst, Reg(other));
	}
	if (shift != 0) {
		Calc(out, CCALC_SHL, dst, Number(shift));
	}
	if (isNegative) {
		int t = code->nextReg++;
		Move(out, t, Reg(dst));
		Move(out, dst, Number(0));
		Calc(out, CCALC_SUB, dst, Reg(t));
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// Bias
// Desc		: 符号ありの数を 2 のべき乗で割る前に足す数を作る。負なら 2^shift - 1、そうでなければ 0。シフトは切り捨てる向きが違うため
// Param	: 関数
//			: 格納先
//			: 割られる数のレジスタ
//			: 2 の何乗か
// Return	: 足す数のレジスタ
//--------------------------------------------------------------------------------------------------
static int Bias(CODE *code, std::vector<INST> *out, int source, int shift)
{
	int t = code->nextReg++;
	Move(out, t, Reg(source));
	if (shift > 1) {
		Calc(out, CCALC_SAR, t, Number(31));
	}
	Calc(out, CCALC_SHR, t, Number(32 - shift));
	return (t);
}
//--------------------------------------------------------------------------------------------------
// DivideSigned
// Desc		: 符号ありの割り算を、掛け算の上の32ビットにする。n / d = (n × M) >> (32 + s)。負のときは 1 を足す
// Param	: 関数
//			: 格納先
//			: 割られる数のレジスタ
//			: 割る数（3 以上 0x7FFFFFFF 以下で、2 のべき乗でない）
// Return	: 商のレジスタ
//--------------------------------------------------------------------------------------------------
static int DivideSigned(CODE *code, std::vector<INST> *out, int source, u32 value)
{
	// 正しくなる、一番小さい s を探す。M = 2^(32+s) / d を切り上げたもので、誤差が 2^(s+1) 以下ならよい（n は 2^31 以下のため）
	int shift = 0;
	u64 magic;
	for (;; shift++) {
		u64 power = 1ull << (32 + shift);
		magic = power / value + 1;
		if ((magic * value - power) <= (2ull << shift)) {
			break;
		}
	}
	int m = code->nextReg++;
	int q = code->nextReg++;
	int sign = code->nextReg++;
	Move(out, m, Number((s32)(u32)magic));
	Move(out, q, Reg(source));
	Calc(out, CCALC_MULH, q, Reg(m));
	if ((magic & 0x80000000u) != 0) {
		// 32ビットの符号ありの数としては、2^32 だけ小さくなるので、その分を足す
		Calc(out, CCALC_ADD, q, Reg(source));
	}
	if (shift != 0) {
		Calc(out, CCALC_SAR, q, Number(shift));
	}
	Move(out, sign, Reg(source));
	Calc(out, CCALC_SHR, sign, Number(31));
	Calc(out, CCALC_ADD, q, Reg(sign));
	return (q);
}
//--------------------------------------------------------------------------------------------------
// DivideUnsigned
// Desc		: 符号なしの割り算を、掛け算の上の32ビットにする
// Param	: 関数
//			: 格納先
//			: 割られる数のレジスタ
//			: 割る数（3 以上 0x7FFFFFFF 以下で、2 のべき乗でない）
// Return	: 商のレジスタ
//--------------------------------------------------------------------------------------------------
static int DivideUnsigned(CODE *code, std::vector<INST> *out, int source, u32 value)
{
	// M = 2^(32+s) / d を切り上げたもので、誤差が 2^s 以下ならよい。M は 33ビットになることがある
	int shift = 0;
	u64 magic;
	for (;; shift++) {
		u64 power = 1ull << (32 + shift);
		magic = power / value + 1;
		if ((magic * value - power) <= (1ull << shift)) {
			break;
		}
	}
	int m = code->nextReg++;
	int q = code->nextReg++;
	Move(out, m, Number((s32)(u32)magic));
	Move(out, q, Reg(source));
	Calc(out, CCALC_MULHU, q, Reg(m));
	if (magic > 0xFFFFFFFFull) {
		// 33ビット目の分は、n そのもの。q + n があふれないように、(n - q) / 2 + q にする
		int t = code->nextReg++;
		Move(out, t, Reg(source));
		Calc(out, CCALC_SUB, t, Reg(q));
		Calc(out, CCALC_SHR, t, Number(1));
		Calc(out, CCALC_ADD, q, Reg(t));
		shift--;
	}
	if (shift != 0) {
		Calc(out, CCALC_SHR, q, Number(shift));
	}
	return (q);
}
//--------------------------------------------------------------------------------------------------
// Divide
// Desc		: 定数の割り算と余りを、速い命令にする。dst は、割られる数で、結果も入る
// Param	: 関数
//			: 格納先
//			: 計算（DIV、DIVU、MOD、MODU）
//			: レジスタ
//			: 割る数
// Return	: できたら true。false なら、何も足していない
//--------------------------------------------------------------------------------------------------
static bool Divide(CODE *code, std::vector<INST> *out, CCalc calc, int dst, u32 value)
{
	bool isSignedCalc = (calc == CCALC_DIV) || (calc == CCALC_MOD);
	bool isRest = (calc == CCALC_MOD) || (calc == CCALC_MODU);
	if ((value == 0) || (value > (isSignedCalc ? 0x7FFFFFFFu : 0x80000000u))) {
		return (false);				// 大きすぎる数は、64ビットでも計算できない
	}
	int shift = Log2(value);
	if (value == 1) {
		if (isRest) {
			Move(out, dst, Number(0));
		}
		return (true);
	}
	if (shift > 0) {
		int bias = isSignedCalc ? Bias(code, out, dst, shift) : -1;
		if (isSignedCalc) {
			Calc(out, CCALC_ADD, dst, Reg(bias));
		}
		if (!isRest) {
			Calc(out, isSignedCalc ? CCALC_SAR : CCALC_SHR, dst, Number(shift));
			return (true);
		}
		if (shift <= 16) {
			INST i = emptyInst(CIR_CALC3);
			i.calc = CCALC_AND;
			i.dst = dst;
			i.a = Reg(dst);
			i.b = Number((s32)(value - 1));
			out->push_back(i);
		}
		else {
			Calc(out, CCALC_SHL, dst, Number(32 - shift));
			Calc(out, CCALC_SHR, dst, Number(32 - shift));
		}
		if (isSignedCalc) {
			Calc(out, CCALC_SUB, dst, Reg(bias));
		}
		return (true);
	}
	std::vector<INST> back;
	int q = -1;
	if (isRest) {
		// 余りは n - 商 × d。d の掛け算も速くならなければ、div のほうがよい
		int t = code->nextReg++;
		if (!Multiply(code, &back, t, value)) {
			return (false);
		}
		q = isSignedCalc ? DivideSigned(code, out, dst, value) : DivideUnsigned(code, out, dst, value);
		Move(out, t, Reg(q));
		out->insert(out->end(), back.begin(), back.end());
		Calc(out, CCALC_SUB, dst, Reg(t));
		return (true);
	}
	q = isSignedCalc ? DivideSigned(code, out, dst, value) : DivideUnsigned(code, out, dst, value);
	Move(out, dst, Reg(q));
	return (true);
}

//--------------------------------------------------------------------------------------------------
// reduceCalc
// Desc		: b が定数の掛け算と割り算を直す。直せないものは、定数をレジスタに入れる
// Param	: 関数
// Return	: なし
//--------------------------------------------------------------------------------------------------
void reduceCalc(CODE *code)
{
	std::vector<INST> out;
	std::vector<INST> insts;
	insts.swap(code->insts);
	for (size_t i = 0; i < insts.size(); i++) {
		INST inst = insts[i];
		bool isTarget = (inst.op == CIR_CALC) && !inst.b.isReg && (inst.calc >= CCALC_MUL) && (inst.calc <= CCALC_MODU);
		if (!isTarget) {
			out.push_back(inst);
			continue;
		}
		bool done = (inst.calc == CCALC_MUL) ? Multiply(code, &out, inst.dst, (u32)inst.b.value) :
			Divide(code, &out, inst.calc, inst.dst, (u32)inst.b.value);
		if (!done) {
			int r = code->nextReg++;
			Move(&out, r, inst.b);
			inst.b = Reg(r);
			out.push_back(inst);
		}
	}
	code->insts.swap(out);
}

}	// c
}	// c62dev
