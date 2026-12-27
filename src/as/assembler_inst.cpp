//--------------------------------------------------------------------------------------------------
// File		: assembler_inst.cpp
// Desc		: アセンブラの本体のうち、機械語命令と、命令の展開
//
// 出典: FXAS.TXT（第3章 アドレッシングモード、第6章 命令展開）、実物の fxas の出力（命令、サイズ、オペランドの
//       組み合わせ約2万3千行を通して、fxas が受け付けたものは、同じバイト列とリロケーションになることを確認した）
//
// 【大きさの決め方】
//   どの命令に展開するかは、パス1で決める。パス2では、パス1の結果をそのまま使う（ラベルの位置が変わらないように）。
//   パス1でまだ定義のないシンボルを使った式は、値が小さくても、32ビットの形にする（fxas も同じ）
// 【32ビットの値を作る形】
//   数: -16〜15 は mov、-32768〜32767 は movea、下位16ビットが 0 なら movhi、ほかは movhi と movea
//   ゼロページのシンボル（.zextern、zero クラスのセグメント）: movea #式,zero,reg
//   レジスタ相対のシンボル（.zextern[gp]、offset クラスのセグメント）: movea #式,gp,reg
//   ほかのシンボル: movhi と movea
// 【CAUTION】（資料と実物の fxas が違うもの。実物に合わせた）
//   - ラベルの内容を読み書きする展開は、資料では movhi、movea、ld の3命令。実物は movhi #hi1( )、ld lo( )(at) の2命令
//   - サイズ .b、.h、.ub、.uh の計算（add.b など）で、レジスタか即値からレジスタへの計算は、資料に例があるが、
//     実物はエラーにする
//   - 数の and、or、xor で、0〜65535 に収まらない負の数は、at に入れてから計算する
//   - cmp.s の、結果の側がメモリの形は、比べた後に同じ値を書き戻す（fxas がそうする。ほかのサイズの cmp は書き戻さない）
//   - -z は、bcond と br だけを広げる。別のセグメントと外部のシンボルへの分岐は、必ず広げる。jr と jcond は縮めない
//   - 1つの式に、ゼロページとレジスタ相対のシンボルが混ざったら、最後のシンボルに合わせる
// 【fxas と違えたもの】
//   - fxas の jvc と、-z で広げた bvc は、自分自身に飛び続けるコードになる（bvs の飛び先が 0）。
//     ここでは、ほかの条件と同じく次の命令に飛ばす
//   - 展開で at を使うのに、オペランドにも at があって、値が壊れる場合は、エラーにする（mov at,label など）
//   - fxas の -z は、外部のシンボルへの条件分岐を広げると、直前の分岐の値をリロケーションに書いてしまう。ここでは、正しく書く
//   - ゼロページのシンボルの差を外部シンボルに掛けた式（#e1*(z1-z0) など）を、fxas はゼロページと間違えて、上位16ビットを
//     捨てる。ここでは、32ビットの形にする
//   - not #数,reg を使える（fxas は、シンボルなら受け付けて、数だとエラーにする）
//   - 資料にない形（ld.s、st.ub、jmp label、jr reg、in.w label,reg など）は、fxas が受け付けても、エラーにする
//--------------------------------------------------------------------------------------------------
#include "assembler.h"

using namespace c62dev::hufile;

#define	AS_REG_ZERO			(0)
#define	AS_REG_AT			(1)			// アセンブラが展開に使うレジスタ
#define	AS_REG_GP			(4)

// 展開に使う命令（1つ目のハーフワード） 
#define	ASCODE_MOV			(0x0000)
#define	ASCODE_MOV_IMM5		(0x4000)
#define	ASCODE_ADD_IMM5		(0x4400)
#define	ASCODE_NOT			(0x3C00)
#define	ASCODE_SHL_IMM5		(0x5000)
#define	ASCODE_SAR_IMM5		(0x5C00)
#define	ASCODE_SETF			(0x4800)
#define	ASCODE_LDSR			(0x7000)
#define	ASCODE_STSR			(0x7400)
#define	ASCODE_BRANCH		(0x8000)
#define	ASCODE_MOVEA		(0xA000)
#define	ASCODE_ADDI			(0xA400)
#define	ASCODE_JR			(0xA800)
#define	ASCODE_ANDI			(0xB400)
#define	ASCODE_MOVHI		(0xBC00)
#define	ASCODE_LD			(0xC000)	// サイズの番号を足す
#define	ASCODE_ST			(0xD000)
#define	ASCODE_FLOAT		(0xF800)

#define	ASCOND_ALWAYS		(5)			// 条件の番号。br、bra 

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// AccessCode
// Desc		: ld、st、in、out の命令の番号に足す、サイズの番号
// Param	: サイズ
// Return	: 足す値
//--------------------------------------------------------------------------------------------------
static u32 AccessCode(AsSize size)
{
	switch (size) {
	case ASSIZE_B:
	case ASSIZE_UB:
		return (0x0000);
	case ASSIZE_H:
	case ASSIZE_UH:
		return (0x0400);
	default:
		return (0x0C00);
	}
}
//--------------------------------------------------------------------------------------------------
// AccessBytes
// Desc		: サイズのバイト数
// Param	: サイズ
// Return	: 1、2、4
//--------------------------------------------------------------------------------------------------
static s32 AccessBytes(AsSize size)
{
	switch (size) {
	case ASSIZE_B:
	case ASSIZE_UB:
		return (1);
	case ASSIZE_H:
	case ASSIZE_UH:
		return (2);
	default:
		return (4);
	}
}
//--------------------------------------------------------------------------------------------------
// IsWord
// Desc		: レジスタの幅いっぱいを使うサイズか
// Param	: サイズ
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsWord(AsSize size)
{
	return (AccessBytes(size) == 4);
}

//--------------------------------------------------------------------------------------------------
// オペランドを読む 
//--------------------------------------------------------------------------------------------------
//--------------------------------------------------------------------------------------------------
// TryRegister
// Desc		: レジスタの名前があれば読む
// Param	: 位置
//			: 番号の格納先
// Return	: 読んだら true。なければ、位置は変わらない
//--------------------------------------------------------------------------------------------------
bool Assembler::TryRegister(ASCURSOR *cur, u32 *reg)
{
	size_t start = cur->pos;
	std::string name;
	if (readName(cur, &name)) {
		name = toLower(name);
		int no = findRegister(&name);
		if (no >= 0) {
			*reg = (u32)no;
			return (true);
		}
	}
	cur->pos = start;
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ReadRegister
// Desc		: レジスタを読む
// Param	: 位置
//			: 番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadRegister(ASCURSOR *cur, u32 *reg)
{
	return (TryRegister(cur, reg) ? true : Fail("illegal addressing mode"));
}
//--------------------------------------------------------------------------------------------------
// ReadSystemRegister
// Desc		: システムレジスタを読む
// Param	: 位置
//			: 番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadSystemRegister(ASCURSOR *cur, u32 *reg)
{
	std::string name;
	if (!readName(cur, &name)) {
		return (Fail("illegal addressing mode"));
	}
	name = toLower(name);
	int no = findSystemRegister(&name);
	if (no < 0) {
		return (Fail("illegal addressing mode"));
	}
	*reg = (u32)no;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// ReadComma
// Desc		: オペランドの区切りを読む
// Param	: 位置
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadComma(ASCURSOR *cur)
{
	return (acceptChar(cur, ',') ? true : Fail("illegal addressing mode"));
}
//--------------------------------------------------------------------------------------------------
// ReadImmediate
// Desc		: # の付いた式を読む
// Param	: 位置
//			: 値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadImmediate(ASCURSOR *cur, ASVALUE *value)
{
	if (!acceptChar(cur, '#')) {
		return (Fail("illegal addressing mode"));
	}
	return (readExpr(cur, value, &mError));
}
//--------------------------------------------------------------------------------------------------
// TryBase
// Desc		: (reg)、[reg] と、その前後に + か - の付いたものを読む
// Param	: 位置（かっこの上）
//			: 格納先（reg と step）
// Return	: 読んだら true。なければ、位置は変わらない
//--------------------------------------------------------------------------------------------------
bool Assembler::TryBase(ASCURSOR *cur, OPERAND *op)
{
	size_t start = cur->pos;
	for (int i = 0; i < 2; i++) {
		if (!acceptChar(cur, i ? '[' : '(')) {
			continue;
		}
		op->step = ASSTEP_NONE;
		if (acceptChar(cur, '+')) {
			op->step = ASSTEP_PRE_INC;
		}
		else if (acceptChar(cur, '-')) {
			op->step = ASSTEP_PRE_DEC;
		}
		if (TryRegister(cur, &op->reg)) {
			if (op->step == ASSTEP_NONE) {
				if (acceptChar(cur, '+')) {
					op->step = ASSTEP_POST_INC;
				}
				else if (acceptChar(cur, '-')) {
					op->step = ASSTEP_POST_DEC;
				}
			}
			if (acceptChar(cur, i ? ']' : ')')) {
				op->kind = ASOPERAND_MEMORY;
				return (true);
			}
		}
		cur->pos = start;
	}
	return (false);
}
//--------------------------------------------------------------------------------------------------
// ReadOperand
// Desc		: オペランドを1つ読む。形が決まっていない命令で使う
// Param	: 位置
//			: 格納先
//			: _if などの条件の片側なら true（比較の演算子の前で止める）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ReadOperand(ASCURSOR *cur, OPERAND *op, bool side)
{
	bool (*const read)(ASCURSOR *, ASVALUE *, std::string *) = side ? readSide : readExpr;
	op->reg = 0;
	op->step = ASSTEP_NONE;
	mForward = false;
	if (atEnd(cur)) {
		return (Fail("illegal addressing mode"));
	}

	// 即値 
	if (acceptChar(cur, '#')) {
		op->kind = ASOPERAND_IMMEDIATE;
		return (read(cur, &op->value, &mError) && Classify(&op->value, true, &op->shape));
	}

	// レジスタ 
	if (TryRegister(cur, &op->reg)) {
		op->kind = ASOPERAND_REGISTER;
		return (true);
	}
	size_t start = cur->pos;
	std::string name;
	if (readName(cur, &name)) {
		name = toLower(name);
		int no = findSystemRegister(&name);
		if (no >= 0) {
			op->kind = ASOPERAND_SYSTEM;
			op->reg = (u32)no;
			return (true);
		}
		cur->pos = start;
	}

	// メモリ。ディスプレースメントは省略できる（0） 
	setNumber(&op->value, 0);
	if (TryBase(cur, op)) {
		return (true);
	}
	bool indirect = acceptChar(cur, '[');
	if (!indirect) {
		if (!read(cur, &op->value, &mError)) {
			return (false);
		}
		if (TryBase(cur, op)) {
			return (true);
		}
		indirect = acceptChar(cur, '[');
	}
	if (indirect) {
		op->kind = ASOPERAND_INDIRECT;
		if (!readExpr(cur, &op->target, &mError)) {
			return (false);
		}
		return (acceptChar(cur, ']') ? true : Fail("illegal addressing format"));
	}
	op->kind = ASOPERAND_DIRECT;
	return (Classify(&op->value, false, &op->shape));
}
//--------------------------------------------------------------------------------------------------
// Classify
// Desc		: 値を、どの命令で作るかを決める。パス1で決めて、パス2では、覚えておいたものを使う
// Param	: 値
//			: 即値なら true。値(reg) を省略した形（ラベルなど）なら false
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::Classify(ASVALUE *value, bool immediate, SHAPE *shape)
{
	// 展開する命令では、fxas は数の部分を先に計算する（dw や movea では、しない） 
	if (value->type != ASTYPE_ABS) {
		foldTerms(value);
	}
	// .struct[reg] と push の名前は、レジスタからの差。#名前 は、push の名前ならアドレス、.struct の名前なら数 
	bool frame = (value->type == ASTYPE_ABS) && (value->baseReg >= 0) && (!immediate || value->isAddress);
	shape->kind = ASSHAPE_WIDE;
	shape->reg = 0;
	std::vector<SHAPE> *list = &mShapes[mStatement];
	if (mPass == 2) {
		if (mShapeIndex < list->size()) {
			*shape = (*list)[mShapeIndex];
		}
		mShapeIndex++;

		// 後ろで定義した名前だった。32ビットのアドレスの形になっているので、使えない 
		return ((frame && (shape->kind == ASSHAPE_WIDE)) ? Fail("expression not decide") : true);
	}
	if (mForward) {
		// まだ定義のないシンボルがあるので、32ビットの形 
	}
	else if (frame) {
		shape->kind = ASSHAPE_BASE;
		shape->reg = (u32)value->baseReg;
	}
	else if (value->type == ASTYPE_ABS) {
		s32 v = (s32)value->value;
		if ((v >= -16) && (v <= 15)) {
			shape->kind = ASSHAPE_IMM5;
		}
		else if ((v >= -32768) && (v <= 32767)) {
			shape->kind = ASSHAPE_IMM16;
		}
		else {
			shape->kind = ((v & 0xFFFF) == 0) ? ASSHAPE_HIGH : ASSHAPE_NUMBER;
		}
	}
	else {
		for (size_t i = 0; i < value->terms.size(); i++) {
			const ASTERM *t = &value->terms[i];
			int reg = -1;
			if (t->isOp) {
				continue;
			}
			if (t->type == ASTYPE_EXT) {
				reg = (*mSymbols.symbols())[t->value].baseReg;
			}
			else if (t->type == ASTYPE_REL) {
				u32 flags = mSegments[t->seg - 1].flags;
				reg = (flags & HUSEG_FLAG_ZERO) ? AS_REG_ZERO : ((flags & HUSEG_FLAG_OFFSET) ? AS_REG_GP : -1);
			}
			if (reg >= 0) {
				shape->kind = ASSHAPE_BASE;
				shape->reg = (u32)reg;
			}
		}
	}
	list->push_back(*shape);
	return (true);
}

//--------------------------------------------------------------------------------------------------
// 命令の中の値 
//--------------------------------------------------------------------------------------------------
//--------------------------------------------------------------------------------------------------
// AddReloc
// Desc		: リンカーが書き換える場所を記録する（パス2だけ）
// Param	: 場所
//			: 書き込み方（HUREL_KIND_*）
//			: 値
//--------------------------------------------------------------------------------------------------
void Assembler::AddReloc(u32 pos, u32 kind, const ASVALUE *value)
{
	if (mPass != 2) {
		return;
	}
	RELOC r;
	r.pos = pos;
	r.kind = kind;
	r.value = *value;
	Current()->relocs.push_back(r);
}
//--------------------------------------------------------------------------------------------------
// PutField
// Desc		: 命令の中の値を決める。数でなければ、リロケーションを足す
// Param	: 書き換える場所
//			: 書き込み方（HUREL_KIND_*）
//			: 値
//			: 命令に入れる値の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutField(u32 pos, u32 kind, const ASVALUE *value, u32 *field)
{
	*field = 0;
	if (value->isFloat) {
		return (Fail("illegal operand"));
	}
	if (value->isString && (value->text.size() > 4)) {
		return (Fail("string constant too long"));
	}
	if (value->type != ASTYPE_ABS) {
		AddReloc(pos, kind, value);
		return (true);
	}
	// lo( ) は、符号付き16ビットの場所にも、そのまま入れる（ld.w lo($1FFFF)(r1),r2 など） 
	const ASTERM *last = &value->terms[value->terms.size() - 1];
	bool half = last->isOp && (last->op == HUOP_LO);
	s32 v = (s32)value->value;
	*field = value->value;
	switch (kind) {
	case HUREL_KIND_BYTE:
		if ((v < -128) || (v > 255)) {
			return (Fail("byte out of range"));
		}
		break;
	case HUREL_KIND_HALF:
		if ((v < -32768) || (v > 65535)) {
			return (Fail("word out of range"));
		}
		break;
	case HUREL_KIND_DISP16:
		if (!half && ((v < -32768) || (v > 32767))) {
			return (Fail("relative word out of range"));
		}
		break;
	case HUREL_KIND_IMM5:
		if ((v < 0) || (v > 31)) {
			return (Fail("immediate bit field over"));
		}
		break;
	case HUREL_KIND_IMM5S:
		if ((v < -16) || (v > 15)) {
			return (Fail("immediate bit field over"));
		}
		break;
	// 32ビットの値を、2つの命令に分けて入れるもの 
	case HUREL_KIND_LO16:
		*field = value->value & 0xFFFF;
		break;
	case HUREL_KIND_HI16:
		*field = value->value >> 16;
		break;
	case HUREL_KIND_HI1:
		*field = ((value->value >> 16) + ((value->value >> 15) & 1)) & 0xFFFF;
		break;
	default:
		break;
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PutBranch
// Desc		: 分岐先までの差を決める。同じセグメントの中でなければ、リロケーションを足す
// Param	: 命令の位置
//			: 書き込み方（HUREL_KIND_DISP9 か HUREL_KIND_JAL26）
//			: 分岐先
//			: 命令に入れる値の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutBranch(u32 pos, u32 kind, const ASVALUE *value, u32 *field)
{
	s32 limit = (kind == HUREL_KIND_DISP9) ? 0x100 : 0x2000000;
	*field = 0;
	if (value->isFloat || value->isString) {
		return (Fail("illegal operand"));
	}
	bool local = (value->type == ASTYPE_REL) && (value->seg == (mSeg + 1));
	if ((value->type == ASTYPE_EXT) || ((value->type == ASTYPE_REL) && !local)) {
		AddReloc(pos, kind, value);
		return (true);
	}
	s32 v = (s32)(local ? (value->value - pos) : value->value);
	if ((v < -limit) || (v >= limit)) {
		return (Fail("immediate bit field over"));
	}
	if ((v & 1) != 0) {
		return (Fail("illegal range value"));
	}
	if (local) {
		*field = (u32)v;
	}
	else {
		AddReloc(pos, kind, value);
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// PutImm16
// Desc		: 16ビットの即値を持つ命令（4バイト）を置く
// Param	: 命令（1つ目のハーフワード）
//			: 即値
//			: 書き込み方（HUREL_KIND_*）
//			: reg1、reg2
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutImm16(u32 code, const ASVALUE *value, u32 kind, u32 reg1, u32 reg2)
{
	u32 field;
	bool ok = PutField(Current()->size + 2, kind, value, &field);

	// 失敗しても、大きさは進める（後ろの行に、余分なエラーを出さない） 
	bool placed = PutData(code | (reg2 << 5) | reg1, 2);
	return (PutData(field, 2) && placed && ok);
}
//--------------------------------------------------------------------------------------------------
// PutImm5
// Desc		: 5ビットの即値を持つ命令（2バイト）を置く
// Param	: 命令（1つ目のハーフワード）
//			: 即値
//			: 書き込み方（HUREL_KIND_IMM5 か HUREL_KIND_IMM5S）
//			: reg2
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutImm5(u32 code, const ASVALUE *value, u32 kind, u32 reg2)
{
	u32 field;
	bool ok = PutField(Current()->size, kind, value, &field);
	return (PutData(code | (reg2 << 5) | (field & 31), 2) && ok);
}
//--------------------------------------------------------------------------------------------------
// PutReg
// Desc		: レジスタだけの命令（2バイト）を置く
// Param	: 命令
//			: reg1（5ビットの数を入れることもある）、reg2
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutReg(u32 code, u32 reg1, u32 reg2)
{
	return (PutData(code | (reg2 << 5) | (reg1 & 31), 2));
}

//--------------------------------------------------------------------------------------------------
// 命令の展開の部品 
//--------------------------------------------------------------------------------------------------
// CheckAt
// Desc		: 展開で at を書き換えた後に使うレジスタが、at でないか調べる
// Param	: レジスタ
// Return	: at でなければ true
//--------------------------------------------------------------------------------------------------
bool Assembler::CheckAt(u32 reg)
{
	return ((reg != AS_REG_AT) ? true : Fail("register at is used by macro expansion"));
}
//--------------------------------------------------------------------------------------------------
// CheckBase
// Desc		: 展開で at を書き換えた後に使うメモリのオペランドが、at からの差でないか調べる
// Param	: オペランド
// Return	: at からの差でなければ true
//--------------------------------------------------------------------------------------------------
bool Assembler::CheckBase(const OPERAND *op)
{
	if (op->kind == ASOPERAND_MEMORY) {
		return (CheckAt(op->reg));
	}
	return (((op->kind == ASOPERAND_DIRECT) && (op->shape.kind == ASSHAPE_BASE)) ? CheckAt(op->shape.reg) : true);
}
//--------------------------------------------------------------------------------------------------
// LoadImmediate
// Desc		: 即値をレジスタに入れる
// Param	: 即値
//			: サイズ（リンクするまで決まらない値の、ビット幅になる）
//			: 入れるレジスタ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::LoadImmediate(const OPERAND *op, AsSize size, u32 reg)
{
	const ASVALUE *v = &op->value;
	switch (op->shape.kind) {
	case ASSHAPE_IMM5:
		return (PutImm5(ASCODE_MOV_IMM5, v, HUREL_KIND_IMM5S, reg));
	case ASSHAPE_IMM16:
		return (PutImm16(ASCODE_MOVEA, v, HUREL_KIND_DISP16, AS_REG_ZERO, reg));
	case ASSHAPE_HIGH:
		return (PutImm16(ASCODE_MOVHI, v, HUREL_KIND_HI16, AS_REG_ZERO, reg));
	case ASSHAPE_NUMBER:
		break;
	default:
		if (size == ASSIZE_B) {
			return (PutImm5(ASCODE_MOV_IMM5, v, HUREL_KIND_IMM5S, reg));
		}
		if (!IsWord(size)) {
			return (PutImm16(ASCODE_MOVEA, v, HUREL_KIND_HALF, AS_REG_ZERO, reg));
		}
		if (op->shape.kind == ASSHAPE_BASE) {
			u32 kind = (op->shape.reg == AS_REG_ZERO) ? HUREL_KIND_LO16 : HUREL_KIND_HALF;
			return (PutImm16(ASCODE_MOVEA, v, kind, op->shape.reg, reg));
		}
		break;
	}
	return (PutImm16(ASCODE_MOVHI, v, HUREL_KIND_HI1, AS_REG_ZERO, reg) && PutImm16(ASCODE_MOVEA, v, HUREL_KIND_LO16, reg, reg));
}
//--------------------------------------------------------------------------------------------------
// ResolveAddress
// Desc		: メモリのオペランドを、1つの ld か st で使える形（レジスタとディスプレースメント）にする
// Param	: オペランド
//			: アドレスを作るのに at を使ってよいなら true
//			: 格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::ResolveAddress(const OPERAND *op, bool canUseAt, ADDRESS *addr)
{
	addr->disp = &op->value;
	addr->kind = HUREL_KIND_DISP16;
	addr->reg = op->reg;
	if (op->kind == ASOPERAND_MEMORY) {
		return (true);
	}
	if (op->kind == ASOPERAND_DIRECT) {
		if ((op->shape.kind == ASSHAPE_IMM5) || (op->shape.kind == ASSHAPE_IMM16)) {
			addr->reg = AS_REG_ZERO;
			return (true);
		}
		if (op->shape.kind == ASSHAPE_BASE) {
			addr->reg = op->shape.reg;
			return (true);
		}
	}
	if (!canUseAt || ((op->kind != ASOPERAND_DIRECT) && (op->kind != ASOPERAND_INDIRECT))) {
		return (Fail("illegal addressing mode"));
	}
	addr->reg = AS_REG_AT;
	if (op->kind == ASOPERAND_DIRECT) {
		addr->kind = HUREL_KIND_LO16;
		return (PutImm16(ASCODE_MOVHI, &op->value, HUREL_KIND_HI1, AS_REG_ZERO, AS_REG_AT));
	}
	return (PutImm16(ASCODE_MOVHI, &op->target, HUREL_KIND_HI1, AS_REG_ZERO, AS_REG_AT)
		&& PutImm16(ASCODE_LD | AccessCode(ASSIZE_W), &op->target, HUREL_KIND_LO16, AS_REG_AT, AS_REG_AT));
}
//--------------------------------------------------------------------------------------------------
// PutStep
// Desc		: (reg+)、(-reg) などの、レジスタの更新を置く
// Param	: オペランド
//			: サイズ
//			: true なら、読み書きの前の更新。false なら、後の更新
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutStep(const OPERAND *op, AsSize size, bool before)
{
	s32 n = AccessBytes(size);
	switch (op->step) {
	case ASSTEP_PRE_INC:
		return (!before || PutReg(ASCODE_ADD_IMM5, (u32)n, op->reg));
	case ASSTEP_PRE_DEC:
		return (!before || PutReg(ASCODE_ADD_IMM5, (u32)-n, op->reg));
	case ASSTEP_POST_INC:
		return (before || PutReg(ASCODE_ADD_IMM5, (u32)n, op->reg));
	case ASSTEP_POST_DEC:
		return (before || PutReg(ASCODE_ADD_IMM5, (u32)-n, op->reg));
	default:
		return (true);
	}
}
//--------------------------------------------------------------------------------------------------
// PutZeroExtend
// Desc		: .ub と .uh のときに、読んだ値の上のビットを 0 にする
// Param	: サイズ
//			: レジスタ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutZeroExtend(AsSize size, u32 reg)
{
	if ((size != ASSIZE_UB) && (size != ASSIZE_UH)) {
		return (true);
	}
	ASVALUE mask;
	setNumber(&mask, (size == ASSIZE_UB) ? 0xFF : 0xFFFF);
	return (PutImm16(ASCODE_ANDI, &mask, HUREL_KIND_HALF, reg, reg));
}
//--------------------------------------------------------------------------------------------------
// LoadMemory
// Desc		: メモリからレジスタに読む
// Param	: オペランド
//			: 命令（ld か in か caxi。サイズの番号を足したもの）
//			: サイズ
//			: アドレスを作るのに at を使ってよいなら true
//			: 入れるレジスタ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::LoadMemory(const OPERAND *op, u32 code, AsSize size, bool canUseAt, u32 reg)
{
	ADDRESS addr;
	return (ResolveAddress(op, canUseAt, &addr)
		&& PutStep(op, size, true)
		&& PutImm16(code, addr.disp, addr.kind, addr.reg, reg)
		&& PutStep(op, size, false));
}
//--------------------------------------------------------------------------------------------------
// StoreMemory
// Desc		: レジスタの値をメモリに書く
// Param	: オペランド
//			: 命令（st か out。サイズの番号を足したもの）
//			: サイズ
//			: アドレスを作るのに at を使ってよいなら true
//			: 書くレジスタ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::StoreMemory(const OPERAND *op, u32 code, AsSize size, bool canUseAt, u32 reg)
{
	ADDRESS addr;
	if (!ResolveAddress(op, canUseAt, &addr)) {
		return (false);
	}
	// アドレスを at に作ったら、書く値は at に置けない 
	if ((op->kind != ASOPERAND_MEMORY) && (addr.reg == AS_REG_AT) && !CheckAt(reg)) {
		return (false);
	}
	return (PutStep(op, size, true)
		&& PutImm16(code, addr.disp, addr.kind, addr.reg, reg)
		&& PutStep(op, size, false));
}

//--------------------------------------------------------------------------------------------------
// 命令ごとの処理 
//--------------------------------------------------------------------------------------------------
// InstMov
// Desc		: mov（FXAS.TXT の 6.1 と 6.3）
// Param	: 位置（オペランドの上）
//			: サイズ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::InstMov(ASCURSOR *cur, AsSize size)
{
	OPERAND src;
	OPERAND dst;
	return (ReadOperand(cur, &src, false) && ReadComma(cur) && ReadOperand(cur, &dst, false) && Move(&src, &dst, size));
}
//--------------------------------------------------------------------------------------------------
// Move
// Desc		: mov を展開する
// Param	: 元のオペランド
//			: 先のオペランド
//			: サイズ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::Move(OPERAND *src, OPERAND *dst, AsSize size)
{
	src->value.isFloat = false;		// 浮動小数点数は、そのビットを入れる 

	// レジスタへ 
	if (dst->kind == ASOPERAND_REGISTER) {
		switch (src->kind) {
		case ASOPERAND_IMMEDIATE:
			return (LoadImmediate(src, size, dst->reg));
		case ASOPERAND_SYSTEM:
			return (PutReg(ASCODE_STSR, src->reg, dst->reg));
		case ASOPERAND_REGISTER:
			break;
		default:
			return (LoadMemory(src, ASCODE_LD | AccessCode(size), size, true, dst->reg) && PutZeroExtend(size, dst->reg));
		}
		if ((size == ASSIZE_UB) || (size == ASSIZE_UH)) {
			ASVALUE mask;
			setNumber(&mask, (size == ASSIZE_UB) ? 0xFF : 0xFFFF);
			return (PutImm16(ASCODE_ANDI, &mask, HUREL_KIND_HALF, src->reg, dst->reg));
		}
		if (!PutReg(ASCODE_MOV, src->reg, dst->reg)) {
			return (false);
		}
		if (IsWord(size)) {
			return (true);
		}
		u32 bits = (size == ASSIZE_B) ? 24 : 16;
		return (PutReg(ASCODE_SHL_IMM5, bits, dst->reg) && PutReg(ASCODE_SAR_IMM5, bits, dst->reg));
	}

	// システムレジスタへ 
	if (dst->kind == ASOPERAND_SYSTEM) {
		return ((src->kind == ASOPERAND_REGISTER) ? PutReg(ASCODE_LDSR, dst->reg, src->reg) : Fail("illegal addressing mode"));
	}

	// メモリへ 
	if (src->kind == ASOPERAND_REGISTER) {
		return (StoreMemory(dst, ASCODE_ST | AccessCode(size), size, true, src->reg));
	}
	if ((src->kind != ASOPERAND_IMMEDIATE) || (dst->kind == ASOPERAND_IMMEDIATE)) {
		return (Fail("illegal addressing mode"));
	}
	if (!CheckBase(dst)) {
		return (false);
	}
	return (LoadImmediate(src, size, AS_REG_AT) && StoreMemory(dst, ASCODE_ST | AccessCode(size), size, false, AS_REG_AT));
}
//--------------------------------------------------------------------------------------------------
// PutCalc
// Desc		: レジスタどうしの計算を1つ置く
// Param	: 命令
//			: サイズ（.s なら、浮動小数点の命令があれば、それを使う）
//			: reg1、reg2（結果も入る）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutCalc(const ASOPCODE *op, AsSize size, u32 reg1, u32 reg2)
{
	if ((size == ASSIZE_S) && (op->floatCode != AS_NO_FLOAT)) {
		return (PutReg(ASCODE_FLOAT, reg1, reg2) && PutData(op->floatCode, 2));
	}
	return (PutReg(op->code, reg1, reg2));
}
//--------------------------------------------------------------------------------------------------
// CalcRegister
// Desc		: 計算（結果がレジスタに入るもの）
// Param	: 命令
//			: サイズ
//			: 元のオペランド
//			: 結果のレジスタ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::CalcRegister(const ASOPCODE *op, AsSize size, OPERAND *src, u32 reg)
{
	bool immediate = (src->kind == ASOPERAND_IMMEDIATE);
	if ((src->kind == ASOPERAND_REGISTER) || immediate) {
		if (!IsWord(size)) {
			return (Fail("register operation is not word size"));
		}
		if (!immediate) {
			return (PutCalc(op, size, src->reg, reg));
		}
	}

	// 即値の命令で済むもの 
	if (immediate && (size != ASSIZE_S)) {
		ASVALUE *v = &src->value;
		s32 n = (s32)v->value;
		bool known = (src->shape.kind != ASSHAPE_WIDE) && (src->shape.kind != ASSHAPE_BASE);
		if (op->form == ASFORM_SHIFT) {
			return (PutImm5(op->immCode, v, HUREL_KIND_IMM5, reg));
		}
		if (known && (op->form == ASFORM_LOGIC) && (n >= 0) && (n <= 65535)) {
			return (PutImm16(op->immCode, v, HUREL_KIND_HALF, reg, reg));
		}
		if ((op->form == ASFORM_CMP) && (src->shape.kind == ASSHAPE_IMM5)) {
			return (PutImm5(op->immCode, v, HUREL_KIND_IMM5S, reg));
		}
		// sub は、符号を反転した add にする 
		if (known && ((op->form == ASFORM_ADD) || (op->form == ASFORM_SUB))) {
			bool sub = (op->form == ASFORM_SUB);
			s32 low = sub ? -32767 : -32768;
			s32 high = sub ? 32768 : 32767;
			if ((n >= low) && (n <= high)) {
				if (sub && !negate(v, &mError)) {
					return (false);
				}
				n = (s32)v->value;
				if ((n >= -16) && (n <= 15)) {
					return (PutImm5(ASCODE_ADD_IMM5, v, HUREL_KIND_IMM5S, reg));
				}
				return (PutImm16(ASCODE_ADDI, v, HUREL_KIND_DISP16, reg, reg));
			}
		}
	}

	// at に読んでから計算する 
	if (!CheckAt(reg)) {
		return (false);
	}
	if (immediate) {
		src->value.isFloat = false;
		return (LoadImmediate(src, size, AS_REG_AT) && PutCalc(op, size, AS_REG_AT, reg));
	}
	return (LoadMemory(src, ASCODE_LD | AccessCode(size), size, true, AS_REG_AT)
		&& PutZeroExtend(size, AS_REG_AT)
		&& PutCalc(op, size, AS_REG_AT, reg));
}
//--------------------------------------------------------------------------------------------------
// CalcImmediate
// Desc		: at と即値の計算を1つ置く（結果がメモリに入る計算で使う）
// Param	: 命令
//			: サイズ
//			: 即値
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::CalcImmediate(const ASOPCODE *op, AsSize size, OPERAND *src)
{
	ASVALUE *v = &src->value;
	if (op->form == ASFORM_LOGIC) {
		return (PutImm16(op->immCode, v, HUREL_KIND_HALF, AS_REG_AT, AS_REG_AT));
	}
	if (op->form == ASFORM_SHIFT) {
		return (PutImm5(op->immCode, v, HUREL_KIND_IMM5, AS_REG_AT));
	}
	if ((op->form == ASFORM_MUL) || (size == ASSIZE_S)) {
		return (Fail("illegal addressing mode"));
	}
	if (op->form == ASFORM_CMP) {
		return (PutImm5(op->immCode, v, HUREL_KIND_IMM5S, AS_REG_AT));
	}
	if ((op->form == ASFORM_SUB) && !negate(v, &mError)) {
		return (false);
	}
	bool known = (src->shape.kind != ASSHAPE_WIDE) && (src->shape.kind != ASSHAPE_BASE);
	bool small = known && ((s32)v->value >= -16) && ((s32)v->value <= 15);
	if (small || (AccessBytes(size) == 1)) {
		return (PutImm5(ASCODE_ADD_IMM5, v, HUREL_KIND_IMM5S, AS_REG_AT));
	}
	return (PutImm16(ASCODE_ADDI, v, HUREL_KIND_DISP16, AS_REG_AT, AS_REG_AT));
}
//--------------------------------------------------------------------------------------------------
// InstCalc
// Desc		: 計算の命令（FXAS.TXT の 6.1 と 6.4）
// Param	: 位置（オペランドの上）
//			: 命令
//			: サイズ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::InstCalc(ASCURSOR *cur, const ASOPCODE *op, AsSize size)
{
	OPERAND src;
	OPERAND dst;
	if (!ReadOperand(cur, &src, false)) {
		return (false);
	}

	// オペランドが1つ。add と sub は 1 を足す、引く。シフトは1ビット 
	if (atEnd(cur)) {
		bool step = (op->form == ASFORM_ADD) || (op->form == ASFORM_SUB);
		if ((src.kind != ASOPERAND_REGISTER) || (size != ASSIZE_NONE) || (!step && (op->form != ASFORM_SHIFT))) {
			return (Fail("illegal addressing format"));
		}
		return (PutReg(step ? ASCODE_ADD_IMM5 : op->immCode, (op->form == ASFORM_SUB) ? (u32)-1 : 1, src.reg));
	}
	if (!ReadComma(cur) || !ReadOperand(cur, &dst, false)) {
		return (false);
	}
	return (Calc(op, size, &src, &dst));
}
//--------------------------------------------------------------------------------------------------
// Calc
// Desc		: 計算の命令を展開する
// Param	: 命令
//			: サイズ
//			: 元のオペランド
//			: 計算の相手（結果も入る）のオペランド
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::Calc(const ASOPCODE *op, AsSize size, OPERAND *src, OPERAND *dst)
{
	if (src->kind == ASOPERAND_SYSTEM) {
		return (Fail("illegal addressing mode"));
	}
	if (dst->kind == ASOPERAND_REGISTER) {
		return (CalcRegister(op, size, src, dst->reg));
	}

	// 結果がメモリに入る計算。at に読んで、計算して、書き戻す 
	bool immediate = (src->kind == ASOPERAND_IMMEDIATE);
	if (!immediate && (src->kind != ASOPERAND_REGISTER)) {
		return (Fail("illegal addressing mode"));
	}
	if (!immediate && !CheckAt(src->reg)) {
		return (false);
	}
	// cmp の結果はフラグだけなので、書き戻さない。(reg+) の更新は、フラグが変わらないように、比べる前に置く 
	if ((op->form == ASFORM_CMP) && (size != ASSIZE_S)) {
		if (!LoadMemory(dst, ASCODE_LD | AccessCode(size), size, true, AS_REG_AT) || !PutZeroExtend(size, AS_REG_AT)) {
			return (false);
		}
		return (immediate ? CalcImmediate(op, size, src) : PutCalc(op, size, src->reg, AS_REG_AT));
	}
	if (!CheckBase(dst)) {
		return (false);
	}
	ADDRESS addr;
	if (!ResolveAddress(dst, false, &addr)
		|| !PutStep(dst, size, true)
		|| !PutImm16(ASCODE_LD | AccessCode(size), addr.disp, addr.kind, addr.reg, AS_REG_AT)
		|| !PutZeroExtend(size, AS_REG_AT)) {
		return (false);
	}
	if (!(immediate ? CalcImmediate(op, size, src) : PutCalc(op, size, src->reg, AS_REG_AT))) {
		return (false);
	}
	return (PutImm16(ASCODE_ST | AccessCode(size), addr.disp, addr.kind, addr.reg, AS_REG_AT) && PutStep(dst, size, false));
}
//--------------------------------------------------------------------------------------------------
// InstLea
// Desc		: lea（FXAS.TXT の 6.3）。アドレスか数をレジスタに入れる
// Param	: 位置（オペランドの上）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::InstLea(ASCURSOR *cur)
{
	OPERAND src;
	u32 reg;
	if (!ReadOperand(cur, &src, false) || !ReadComma(cur) || !ReadRegister(cur, &reg)) {
		return (false);
	}
	if (src.kind == ASOPERAND_IMMEDIATE) {
		src.value.isFloat = false;
		return (LoadImmediate(&src, ASSIZE_W, reg));
	}
	if ((src.kind == ASOPERAND_MEMORY) && (src.step == ASSTEP_NONE)) {
		return (PutImm16(ASCODE_MOVEA, &src.value, HUREL_KIND_HALF, src.reg, reg));
	}
	if (src.kind != ASOPERAND_DIRECT) {
		return (Fail("illegal addressing mode"));
	}
	switch (src.shape.kind) {
	case ASSHAPE_IMM5:
	case ASSHAPE_IMM16:
		return (PutImm16(ASCODE_MOVEA, &src.value, HUREL_KIND_HALF, AS_REG_ZERO, reg));
	case ASSHAPE_BASE:
		return (PutImm16(ASCODE_MOVEA, &src.value, HUREL_KIND_HALF, src.shape.reg, reg));
	default:
		return (LoadImmediate(&src, ASSIZE_W, reg));
	}
}
//--------------------------------------------------------------------------------------------------
// InstNeg
// Desc		: neg（FXAS.TXT の 6.4）。符号を反転する
// Param	: 位置（オペランドの上）
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::InstNeg(ASCURSOR *cur)
{
	u32 reg1;
	u32 reg2;
	if (!ReadRegister(cur, &reg1)) {
		return (false);
	}
	reg2 = reg1;
	if (acceptChar(cur, ',') && !ReadRegister(cur, &reg2)) {
		return (false);
	}
	return (PutReg(ASCODE_NOT, reg1, reg2) && PutReg(ASCODE_ADD_IMM5, 1, reg2));
}
//--------------------------------------------------------------------------------------------------
// PutJump
// Desc		: disp26 の分岐を置く
// Param	: 命令（jr か jal）
//			: 分岐先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutJump(u32 code, const ASVALUE *value)
{
	u32 field;
	bool ok = PutBranch(Current()->size, HUREL_KIND_JAL26, value, &field);
	bool placed = PutData(code | ((field >> 16) & 0x3FF), 2);
	return (PutData(field & 0xFFFF, 2) && placed && ok);
}
//--------------------------------------------------------------------------------------------------
// PutCondition
// Desc		: 条件分岐を置く。-z で広げた行なら、逆の条件で次の命令（6バイト先）に飛ばして、jr を置く
// Param	: 条件の番号
//			: 分岐先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::PutCondition(u32 condition, const ASVALUE *value)
{
	std::pair<size_t, u32> no(mStatement, mBranchIndex);		// _if などの行には、分岐がいくつもある 
	mBranchIndex++;
	if (mLongBranch && (mWideBranches.find(no) != mWideBranches.end())) {
		if ((condition != ASCOND_ALWAYS) && !PutData(ASCODE_BRANCH | ((condition ^ 8) << 9) | 6, 2)) {
			return (false);
		}
		return (PutJump(ASCODE_JR, value));
	}
	if (mPass == 1) {
		// 届くかどうかは、パス2で調べる。ここで失敗にすると、1行に分岐がいくつもあるとき、後ろの位置がずれる 
		return (PutData(ASCODE_BRANCH, 2));
	}
	u32 field = 0;
	u32 pos = Current()->size;
	bool ok;
	if (mLongBranch) {
		// 同じセグメントの、届く場所だけを、短いまま残す 
		bool local = (value->type == ASTYPE_REL) && (value->seg == (mSeg + 1));
		s32 distance = (s32)(value->value - pos);
		if (!local || (distance < -0x100) || (distance >= 0x100)) {
			mWideBranches.insert(no);
			mGrown = true;
			return (PutData(ASCODE_BRANCH, 2));
		}
	}
	ok = PutBranch(pos, HUREL_KIND_DISP9, value, &field);
	return (PutData(ASCODE_BRANCH | (condition << 9) | (field & 0x1FF), 2) && ok);
}
//--------------------------------------------------------------------------------------------------
// Instruction
// Desc		: 機械語命令と、展開する命令を処理する
// Param	: 位置（オペランドの上）
//			: 命令
//			: サイズ
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool Assembler::Instruction(ASCURSOR *cur, const ASOPCODE *op, AsSize size)
{
	u32 reg1 = 0;
	u32 reg2 = 0;
	ASVALUE v;
	OPERAND mem;
	switch (op->form) {
	case ASFORM_NONE:
		return (PutData(op->code, 2));
	case ASFORM_MOV:
		return (InstMov(cur, size));
	case ASFORM_ADD:
	case ASFORM_SUB:
	case ASFORM_CMP:
	case ASFORM_LOGIC:
	case ASFORM_MUL:
	case ASFORM_SHIFT:
		return (InstCalc(cur, op, size));
	case ASFORM_LEA:
		return (InstLea(cur));
	case ASFORM_NEG:
		return (InstNeg(cur));
	case ASFORM_STEP:
		return (ReadRegister(cur, &reg2) && PutReg(ASCODE_ADD_IMM5, op->code, reg2));
	case ASFORM_SETF:
		return (ReadImmediate(cur, &v) && ReadComma(cur) && ReadRegister(cur, &reg2) && PutImm5(op->code, &v, HUREL_KIND_IMM5, reg2));
	case ASFORM_SETCC:
		return (ReadRegister(cur, &reg2) && PutReg(ASCODE_SETF, op->code, reg2));
	case ASFORM_IMM16:
	case ASFORM_IMM16S:
		return (ReadImmediate(cur, &v) && ReadComma(cur) && ReadRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2)
			&& PutImm16(op->code, &v, (op->form == ASFORM_IMM16) ? HUREL_KIND_HALF : HUREL_KIND_DISP16, reg1, reg2));
	case ASFORM_LOAD:
	case ASFORM_CAXI:
		if (!ReadOperand(cur, &mem, false) || !ReadComma(cur) || !ReadRegister(cur, &reg2)) {
			return (false);
		}
		if (op->form == ASFORM_CAXI) {
			return (LoadMemory(&mem, op->code, ASSIZE_W, false, reg2));
		}
		// in.ub と in.uh には、上のビットを 0 にする命令は要らない（in は、もともと 0 で埋める） 
		return (LoadMemory(&mem, op->code | AccessCode(size), size, false, reg2)
			&& ((op->code != ASCODE_LD) || PutZeroExtend(size, reg2)));
	case ASFORM_STORE:
		return (ReadRegister(cur, &reg2) && ReadComma(cur) && ReadOperand(cur, &mem, false)
			&& StoreMemory(&mem, op->code | AccessCode(size), size, false, reg2));
	case ASFORM_JMP:
		return (ReadRegister(cur, &reg1) && PutReg(op->code, reg1, 0));
	case ASFORM_BRANCH:
		return (readExpr(cur, &v, &mError) && PutCondition(op->code, &v));
	case ASFORM_JUMP:
		return (readExpr(cur, &v, &mError) && PutJump(op->code, &v));
	case ASFORM_JCC:
		// 逆の条件で、次の命令（6バイト先）に飛ばす 
		return (readExpr(cur, &v, &mError) && PutData(ASCODE_BRANCH | ((op->code ^ 8u) << 9) | 6, 2) && PutJump(ASCODE_JR, &v));
	case ASFORM_TRAP:
		return (readExpr(cur, &v, &mError) && PutImm5(op->code, &v, HUREL_KIND_IMM5, 0));
	case ASFORM_LDSR:
		return (ReadRegister(cur, &reg2) && ReadComma(cur) && ReadSystemRegister(cur, &reg1) && PutReg(op->code, reg1, reg2));
	case ASFORM_STSR:
		return (ReadSystemRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2) && PutReg(op->code, reg1, reg2));
	case ASFORM_FLOAT:
		return (ReadRegister(cur, &reg1) && ReadComma(cur) && ReadRegister(cur, &reg2)
			&& PutReg(ASCODE_FLOAT, reg1, reg2) && PutData(op->code, 2));
	}
	return (Fail("bad opecode"));
}

}	// as
}	// c62dev
