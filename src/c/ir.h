//--------------------------------------------------------------------------------------------------
// File		: ir.h
// Desc		: huzc の中間の命令。V810 の命令に近いが、レジスタの数に制限がない
//
// 【レジスタの番号】 0 から 31 は V810 のレジスタ。CIR_VIRTUAL から上は、仮のレジスタ（regalloc.cpp が、本物を割り当てる）
// 【命令の形】 CIR_CALC は、V810 と同じく、dst = dst op b の2項。ほかは、dst と a と b が別でよい
// 【スタックの形】（番地の小さいほうから。形は fxcc と同じ）
//   0(sp)  呼ぶ関数に渡す引数 / ローカル変数 / 退避した rs0-rs9 と link / ra0-ra3 で来た引数の置き場所 / スタックで来た引数
//   ra で来た引数の置き場所は、スタックで来た引数と続いている。だから ... のある関数は、最後の引数の番地から順に読める
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_IR_H__
#define	__C62DEV_C_IR_H__

#include "ast.h"

namespace c62dev {
namespace c {

#define	CIR_VIRTUAL		(64)		// 仮のレジスタの、最初の番号

// レジスタの番号
#define	CREG_ZERO		(0)
#define	CREG_AT			(1)
#define	CREG_SP			(3)
#define	CREG_GP			(4)
#define	CREG_RA0		(6)
#define	CREG_RG0		(10)
#define	CREG_RS0		(20)
#define	CREG_UT			(30)
#define	CREG_LINK		(31)

enum CIrOp {
	CIR_LABEL = 0,	// label
	CIR_JUMP,		// label へ
	CIR_BRANCH,		// a cond b なら label へ
	CIR_SET,		// dst = (a cond b)
	CIR_MOVE,		// dst = a
	CIR_ADDRESS,	// dst = place の番地
	CIR_HIGH,		// dst = place の番地の上の16ビット（hi1）
	CIR_LOAD,		// dst = place の中身
	CIR_STORE,		// place に a を書く
	CIR_CALC,		// dst = dst calc b
	CIR_CALC3,		// dst = a calc b。b は16ビットの定数。ADD、AND、OR、XOR だけ
	CIR_EXTEND,		// dst = a を、size と isSigned の整数に切り詰めたもの
	CIR_TO_FLOAT,	// dst = a（整数）を実数に
	CIR_TO_INT,		// dst = a（実数）を整数に
	CIR_CALL,		// symbol か、a の番地の関数を呼ぶ
	CIR_IN,			// dst = place（I/O）の中身
	CIR_OUT,		// place（I/O）に a を書く
	CIR_READ_SYSTEM,	// dst = システムレジスタ value
	CIR_WRITE_SYSTEM,	// システムレジスタ value = a
	CIR_ASM,		// text
	CIR_LINE		// value 行目
};

enum CCalc {
	CCALC_ADD = 0,
	CCALC_SUB,
	CCALC_MUL,
	CCALC_DIV,
	CCALC_DIVU,
	CCALC_MOD,
	CCALC_MODU,
	CCALC_AND,
	CCALC_OR,
	CCALC_XOR,
	CCALC_SHL,
	CCALC_SHR,		// 0 を入れる
	CCALC_SAR,		// 符号を入れる
	CCALC_NOT,		// dst = ~b
	CCALC_MULH,		// 掛け算の結果の、上の32ビット（符号あり）
	CCALC_MULHU,	// 同じ（符号なし）
	CCALC_FADD,
	CCALC_FSUB,
	CCALC_FMUL,
	CCALC_FDIV
};

// 条件。CCOND_xxx ^ 1 が、逆の条件
enum CCond {
	CCOND_EQ = 0,
	CCOND_NE,
	CCOND_LT,		// 符号あり
	CCOND_GE,
	CCOND_GT,
	CCOND_LE,
	CCOND_LO,		// 符号なし
	CCOND_HS,
	CCOND_HI,
	CCOND_LS
};

struct OPERAND {
	bool	isReg;
	int		reg;
	s32		value;		// isReg が false のとき
};

enum CPlaceKind {
	CPLACE_NONE = 0,
	CPLACE_REG,			// offset(reg)
	CPLACE_LOW,			// lo(symbol+offset)(reg)。reg は CIR_HIGH で作ったもの
	CPLACE_NEAR,		// symbol+offset(gp)
	CPLACE_ZERO,		// symbol+offset(zero)
	CPLACE_SYMBOL,		// symbol+offset。CIR_HIGH と CIR_ADDRESS だけ
	CPLACE_FRAME,		// ローカル変数など。slot 番の場所 + offset
	CPLACE_OUT,			// 呼ぶ関数に渡す引数 + offset
	CPLACE_IN,			// スタックで来た引数 + offset。ra で来た引数の置き場所は、負
};

struct PLACE {
	CPlaceKind	kind;
	int			reg;
	SYMBOL		*symbol;
	int			slot;
	s32			offset;
};

struct INST {
	CIrOp		op;
	CCalc		calc;
	CCond		cond;
	bool		isFloat;	// CIR_BRANCH と CIR_SET
	bool		isSigned;	// CIR_LOAD と CIR_EXTEND
	bool		isVolatile;	// CIR_LOAD と CIR_STORE。まとめたり、消したりしてはいけない
	u32			size;		// CIR_LOAD、CIR_STORE、CIR_EXTEND、CIR_IN、CIR_OUT
	int			dst;		// なければ -1
	OPERAND		a;
	OPERAND		b;
	PLACE		place;
	SYMBOL		*symbol;
	int			label;
	u32			value;
	const std::string	*text;
};

struct SLOT {
	u32		size;
	u32		align;
	s32		offset;		// sp からの場所。最後に決まる
};

// 1つの関数の、中間の命令
struct CODE {
	const FUNCTION		*function;
	std::vector<INST>	insts;
	std::vector<SLOT>	slots;
	int					nextReg;	// 次の仮のレジスタ
	u32					outSize;	// 呼ぶ関数に渡す引数の大きさ
	u32					homeSize;	// ra で来た引数の置き場所
	bool				hasCall;
	u32					reserved;	// 割り当てに使えない、本物のレジスタ
	u32					savedRegs;	// 使った rs0-rs9
};

// 何も入っていない命令
INST emptyInst(CIrOp op);

// 命令が使う（読む）レジスタと、書くレジスタ
void usedRegs(const INST *inst, std::vector<int> *out);
int definedReg(const INST *inst);

// 命令のレジスタの番号を、置き換える
void replaceReg(INST *inst, int from, int to, bool use, bool define);

}	// c
}	// c62dev

#endif	// __C62DEV_C_IR_H__
