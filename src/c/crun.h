//--------------------------------------------------------------------------------------------------
// File		: crun.h
// Desc		: huzc の実行（コマンドラインの解釈、ファイルの読み書き）
//
// 出典: FXCC.TXT の7章のうち、コンパイラに関係するもの
//
// 【使い方】 huzc [オプション] 入力 [出力]。入力は、huzcp の出力（.p）。出力は、huzas のソース（.s）。省略すると、標準出力
//   -O            最適化する。ローカル変数と引数をレジスタに置いて、opt.h の最適化をする
//   -W数          警告のレベル。1 から 3（何も書かなければ 1）
//   -w            警告を出さない
//   -u            char を unsigned char にする
//   -x            zero も far も付けていない、関数の外の変数と static の変数を、near にする
//   -q            同じ文字列を、1つにまとめる
//   -T            構文木を、標準出力に出して終わる（確かめるため）
//   -v            バージョンを表示する
//   -h、-?        使い方を表示する
// 【エラーの表示】 番号の意味は、FXCC.TXT の8章と同じ
//   "ファイル名", line 行番号: error 番号: 内容
//   "ファイル名", line 行番号: warning 番号: 内容
//   エラーがあれば、出力のファイルは作らない
// 【まだないもの】 -O2、-g、-C、-V、-r、-y、-i、-z。FXCC.TXT にあるものは、あとで足す
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_CRUN_H__
#define	__C62DEV_C_CRUN_H__

#include <stdio.h>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace c {

// 実行する。args はプログラム名を除いた引数。エラーがなければ 0、あれば 1 を返す
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut);

}	// c
}	// c62dev

#endif	// __C62DEV_C_CRUN_H__
