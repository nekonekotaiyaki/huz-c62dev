//--------------------------------------------------------------------------------------------------
// File		: optable.h
// Desc		: V810 の命令とレジスタの名前の表
//
// 出典: FXAS.TXT（NEC の表記との対応表、2.3 予約語、3.1 機械語命令）、V810 ファミリ ユーザーズマニュアル（命令の形式）、
//       実物の fxas の出力（全命令を1つずつ通して、同じバイト列になることを確認した）
//       命令の展開は、FXAS.TXT の第6章と、実物の fxas の出力（assembler_inst.cpp の冒頭）
// 【CAUTION】
//   - レジスタの名前の番号は、実物の fxas で確認した。FXAS.TXT の予約語の一覧にない link（r31）と、hsp（r2）、gp（r4）、
//     tp（r5）、ut（r30）、bs で始まる名前（ビットストリング命令のレジスタ）も、fxas が受け付けるので入れた
//   - trap のオペランドには # を付けない（FXAS.TXT の表のとおり。fxas は、# を付けるとエラーにする）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_OPTABLE_H__
#define	__C62DEV_AS_OPTABLE_H__

#include <string>
#include "common/types.h"

namespace c62dev {
namespace as {

// オペランドの形
enum AsForm {
	ASFORM_NONE = 0,	// なし。code は命令そのもの
	ASFORM_MOV,			// mov。オペランドの組み合わせは FXAS.TXT の 6.3。サイズを付けられる
	ASFORM_ADD,			// ここから ASFORM_SHIFT までは、計算。組み合わせは 6.1 と 6.4。サイズを付けられる
	ASFORM_SUB,
	ASFORM_CMP,
	ASFORM_LOGIC,		// and、or、xor
	ASFORM_MUL,			// mul、div、mulu、divu、not。即値の命令がない
	ASFORM_SHIFT,		// shl、shr、sar
	ASFORM_LEA,			// label,reg か #imm,reg
	ASFORM_STEP,		// inc、dec。reg
	ASFORM_NEG,			// reg か reg1,reg2
	ASFORM_SETF,		// #imm5,reg2
	ASFORM_SETCC,		// setfeq など。reg2
	ASFORM_IMM16,		// #imm16,reg1,reg2（符号なしの範囲も使える）
	ASFORM_IMM16S,		// #imm16,reg1,reg2（符号付き。addi）
	ASFORM_LOAD,		// disp16(reg1),reg2。サイズが要る
	ASFORM_CAXI,		// disp16(reg1),reg2
	ASFORM_STORE,		// reg2,disp16(reg1)。サイズが要る
	ASFORM_JMP,			// reg1
	ASFORM_BRANCH,		// disp9
	ASFORM_JUMP,		// disp26
	ASFORM_JCC,			// jeq など。disp26
	ASFORM_TRAP,		// imm5
	ASFORM_LDSR,		// reg2,システムレジスタ
	ASFORM_STSR,		// システムレジスタ,reg2
	ASFORM_FLOAT		// reg1,reg2。code は2つ目のハーフワードに置く番号
};

// 命令の後ろに付けるサイズ（mov.ub の .ub など）
enum AsSize {
	ASSIZE_NONE = 0,	// 付いていない。.w と同じ
	ASSIZE_B,
	ASSIZE_H,
	ASSIZE_W,
	ASSIZE_S,			// 単精度の浮動小数点数
	ASSIZE_UB,
	ASSIZE_UH,
	ASSIZE_UW
};

#define	AS_NO_FLOAT			(0xFFFF)	// 浮動小数点の命令がない

struct ASOPCODE {
	const char	*name;
	AsForm		form;
	u16			code;		// 命令の1つ目のハーフワード（オペランドの部分は 0）。条件の付く命令は、その番号
	u16			immCode;	// 即値の命令の、1つ目のハーフワード（計算と mov）
	u16			floatCode;	// .s のときの、浮動小数点の命令の番号（ASFORM_FLOAT の code と同じ形）
};

// 命令を探す（name は小文字）。サイズが付いていれば size に入れる。なければ false
bool findOpcode(const std::string *name, ASOPCODE *op, AsSize *size);

// レジスタの番号（name は小文字）。なければ -1
int findRegister(const std::string *name);

// システムレジスタの番号（name は小文字）。なければ -1
int findSystemRegister(const std::string *name);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_OPTABLE_H__
