//--------------------------------------------------------------------------------------------------
// File		: cprun.h
// Desc		: huzcp の実行（コマンドラインの解釈、ファイルの読み書き）
//
// 出典: fxcc が fxcp に渡している引数（実物で確認した）。fxcp の説明書は手元にない
//
// 【使い方】 huzcp [オプション] 入力 [出力]。出力を省略すると、標準出力に出す
//   -D名前[=値]   マクロを定義する（-D 名前 も可）。値を省略すると 1
//   -U名前        マクロの定義を取り消す。-D と -U は、書いた順に処理する
//   -Iフォルダー  #include で探すフォルダー。何度でも書ける
//   -P            # 行番号 "ファイル名" の行を出さない
//   -v、-Vv       バージョンを表示する（-Vv は、fxcc が fxcp に渡す形）
//   -h、-?        使い方を表示する
// 【環境変数】 VINCLUDE: -I の後に探すフォルダー。; で区切る（fxcp と同じ名前）
//   最後に、配ったフォルダーの include を探す（toolhome.h）。環境変数がなくても使える。これは、fxcp にはない
// 【エラーの表示】
//   "ファイル名", line 行番号: error: 内容
//   "ファイル名", line 行番号: warning: 内容
//   エラーがあれば、出力のファイルは作らない。警告だけなら作る
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_CP_CPRUN_H__
#define	__C62DEV_CP_CPRUN_H__

#include <stdio.h>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace cp {

// 実行する。args はプログラム名を除いた引数。エラーがなければ 0、あれば 1 を返す
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut);

}	// cp
}	// c62dev

#endif	// __C62DEV_CP_CPRUN_H__
