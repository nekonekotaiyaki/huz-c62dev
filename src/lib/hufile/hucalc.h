//--------------------------------------------------------------------------------------------------
// File		: hucalc.h
// Desc		: 式の計算。.o の「計算の手順」（hufile.h）の演算子と、アセンブラの式で、同じものを使う
//
// 出典: 番号は、実物の fxas の出力から読み取った。計算の結果は、fxas に数だけの式を通して確かめた
// 【CAUTION】
//   - リンカー（実物の fxlk）が、fxas と同じ計算をするかは、確かめていない。同じだと考えて、1つにしている
//   - 0x1E は、見ていない（|| だと思われるが、fxas は、リンクするまで決まらない式に || を使うとエラーにする）
//   - 計算の決まり（シフトの数、比較、割り算など）は、as/expr.h の冒頭
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_HUCALC_H__
#define	__C62DEV_HUCALC_H__

#include <string>
#include "common/types.h"

namespace c62dev {
namespace hufile {

// 演算子。値は、.o の計算の手順に書く番号
enum HuOperator {
	HUOP_PLUS		= 0x01,
	HUOP_NEG		= 0x02,
	HUOP_NOT		= 0x03,		// ~
	HUOP_HIGH		= 0x04,
	HUOP_LOW		= 0x05,
	HUOP_SBYTE		= 0x06,
	HUOP_REV		= 0x07,
	HUOP_MUL		= 0x08,
	HUOP_DIV		= 0x09,
	HUOP_MOD		= 0x0A,
	HUOP_SHR		= 0x0B,		// >> lsr
	HUOP_SHL		= 0x0C,		// << lsl
	HUOP_ASR		= 0x0D,
	HUOP_ADD		= 0x0E,
	HUOP_SUB		= 0x0F,
	HUOP_EQ			= 0x10,
	HUOP_NE			= 0x11,
	HUOP_LT			= 0x12,
	HUOP_LE			= 0x13,
	HUOP_GT			= 0x14,
	HUOP_GE			= 0x15,
	HUOP_SLT		= 0x16,
	HUOP_SLE		= 0x17,
	HUOP_SGT		= 0x18,
	HUOP_SGE		= 0x19,
	HUOP_AND		= 0x1A,
	HUOP_XOR		= 0x1B,
	HUOP_OR			= 0x1C,
	HUOP_LAND		= 0x1D,		// &&
	HUOP_LNOT		= 0x1F,		// !
	HUOP_HI			= 0x20,
	HUOP_LO			= 0x21,
	HUOP_HI1		= 0x23,
	HUOP_LOR		= 0x100		// ||。.o に書く番号はない（アセンブラの中だけで使う）
};

// 単項演算子か
bool isUnaryOperator(HuOperator op);

// 単項演算。結果は v に入る。失敗したら false で、err に理由が入る
bool calcUnary(HuOperator op, u32 *v, std::string *err);

// 二項演算。失敗したら false で、err に理由が入る
bool calcBinary(HuOperator op, u32 a, u32 b, u32 *out, std::string *err);

}	// hufile
}	// c62dev

#endif	// __C62DEV_HUCALC_H__
