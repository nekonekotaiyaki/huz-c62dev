//--------------------------------------------------------------------------------------------------
// File		: asrun.h
// Desc		: huzas の実行（コマンドラインの解釈、ファイルの読み書き、アセンブル）
//
// 出典: FXAS.TXT（第5章 アセンブラの使用書式）
//
// 【対応するもの】
//   ファイル名        ソース（UTF-8）。1つだけ
//   -o ファイル名     オブジェクトファイルの名前（-oファイル名 も可）。省略すると、ソースの拡張子を .o に変えた名前
//   -u                定義のないシンボルを、外部のシンボルとして扱う
//   -z                届かない条件分岐を、広げる（fxcc が fxas を呼ぶときと同じ）
//   -e                文字列の中の \ を、普通の文字として扱う
//   -s、-S            ソースを標準入力から読む。-o がなければ、出力は TMP.O
//   -h、-?            使い方の表示
// 【未対応（指定するとエラー）】
//   -i -d（.include と .ifdef と一緒に入れる）、-p、-x、-g
// 【エラーの表示】 fxas と同じ形。第7章にあるメッセージは、同じ言葉を使う
//   "ファイル名", line 行番号: メッセージ error
//   その行の内容
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_ASRUN_H__
#define	__C62DEV_AS_ASRUN_H__

#include <stdio.h>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace as {

// 実行する。args はプログラム名を除いた引数。メッセージは out、エラーは errOut に出す。
// 成功なら 0、失敗なら 1 を返す
int run(const std::vector<std::string> *args, FILE *in, FILE *out, FILE *errOut);

// タイトル（バージョンと著作権）を出力する
void printBanner(FILE *out);
// 使い方を出力する
void printUsage(FILE *out, const char *prog);

}	// as
}	// c62dev

#endif	// __C62DEV_AS_ASRUN_H__
