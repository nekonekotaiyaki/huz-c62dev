//--------------------------------------------------------------------------------------------------
// File		: optable.h
// Desc		: V810 の命令とレジスタの名前の表
//
// 出典: FXAS.TXT（NEC の表記との対応表、2.3 予約語、3.1 機械語命令）、V810 ファミリ ユーザーズマニュアル（命令の形式）、
//       実物の fxas の出力（全命令を1つずつ通して、同じバイト列になることを確認した）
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
	ASFORM_REG,			// reg1,reg2
	ASFORM_REGIMM,		// reg1,reg2 か #imm5,reg2（符号付き）。即値の命令は immCode
	ASFORM_REGSHIFT,	// reg1,reg2 か #imm5,reg2（符号なし）。即値の命令は immCode
	ASFORM_SETF,		// #imm5,reg2
	ASFORM_IMM16,		// #imm16,reg1,reg2（符号なしの範囲も使える）
	ASFORM_IMM16S,		// #imm16,reg1,reg2（符号付き。addi）
	ASFORM_LOAD,		// disp16(reg1),reg2
	ASFORM_STORE,		// reg2,disp16(reg1)
	ASFORM_JMP,			// reg1
	ASFORM_BRANCH,		// disp9
	ASFORM_JUMP,		// disp26
	ASFORM_TRAP,		// imm5
	ASFORM_LDSR,		// reg2,システムレジスタ
	ASFORM_STSR,		// システムレジスタ,reg2
	ASFORM_FLOAT		// reg1,reg2。code は2つ目のハーフワードに置く番号
};

struct ASOPCODE {
	const char	*name;
	AsForm		form;
	u16			code;		// 命令の1つ目のハーフワード（オペランドの部分は 0）
	u16			immCode;	// 即値の形のときの、1つ目のハーフワード
};

// 命令を探す（name は小文字）。なければ nullptr
const ASOPCODE *findOpcode(const std::string *name);

// 命令のバイト数（2 か 4）
u32 opcodeSize(const ASOPCODE *op);

// レジスタの番号（name は小文字）。なければ -1
int findRegister(const std::string *name);

// システムレジスタの番号（name は小文字）。なければ -1
int findSystemRegister(const std::string *name);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_OPTABLE_H__
