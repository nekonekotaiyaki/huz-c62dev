//--------------------------------------------------------------------------------------------------
// File		: cpexpr.h
// Desc		: #if と #elif の式を計算する
//
// 出典: ISO/IEC 9899:1990 の 6.8.1 と 6.4
//
// 【決まり】
//   - 32ビットで計算する。u の付いた数と、0x80000000 以上の数は、符号なし。どちらかが符号なしなら、符号なしで計算する
//   - 残っている名前は 0 になる
//   - 文字定数は、Shift-JIS にしたバイトの値（'表' は 0x955C）。1バイトなら、符号付きの char として扱う（'\xFF' は -1）
//   - && || ?: で選ばれなかった側の 0 での割り算は、エラーにしない
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_CP_CPEXPR_H__
#define	__C62DEV_CP_CPEXPR_H__

#include "lexer.h"

namespace c62dev {
namespace cp {

// 式を計算する。defined とマクロは、先に置き換えておく。成功なら true。失敗なら false で、err に理由
bool evaluate(const std::vector<CPTOKEN> *tokens, bool *result, std::string *err);

}	// cp
}	// c62dev

#endif	// __C62DEV_CP_CPEXPR_H__
