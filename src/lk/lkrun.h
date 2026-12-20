//--------------------------------------------------------------------------------------------------
// File		: lkrun.h
// Desc		: huzlk の実行（コマンドラインの解釈、ファイルの読み書き、リンク）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_LKRUN_H__
#define	__C62DEV_LKRUN_H__

#include <stdio.h>
#include <string>
#include <vector>
#include "common/types.h"

namespace c62dev {
namespace lk {

// 実行する。args はプログラム名を除いた引数。メッセージは out、エラーは errOut に出す。
// 成功なら 0、失敗なら 1 を返す
int run(const std::vector<std::string> *args, FILE *out, FILE *errOut);

// タイトル（バージョンと著作権）を出力する
void printBanner(FILE *out);
// 使い方を出力する
void printUsage(FILE *out, const char *prog);

}	// lk
}	// c62dev

#endif	// __C62DEV_LKRUN_H__
