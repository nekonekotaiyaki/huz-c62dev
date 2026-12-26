//--------------------------------------------------------------------------------------------------
// File		: console.h
// Desc		: UTF-8 の文字列を、画面かファイルに出す
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_CONSOLE_H__
#define	__C62DEV_DB_CONSOLE_H__

#include <stdio.h>
#include <string>

namespace c62dev {
namespace db {

// Windows のコンソール（コマンドプロンプトなど）には、文字単位で書く。コンソールの文字コード（CP932 など）には関係なく出る。
// 標準の関数で書くと、文字の途中で分かれて、化けることがある。
// ファイルやパイプ（MSYS2 の端末など）には、UTF-8 のまま書く
void printUtf8(FILE *fp, const std::string &text);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_CONSOLE_H__
