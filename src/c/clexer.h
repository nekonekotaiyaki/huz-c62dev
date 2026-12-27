//--------------------------------------------------------------------------------------------------
// File		: clexer.h
// Desc		: huzc の字句解析。huzcp の出力（UTF-8）を、トークンの並びにする
//
// 出典: ISO/IEC 9899:1990（C90）の 6.1。FXCC.TXT の6章
//
// 【決まり】
//   - 文字列と文字定数は、ここで一度だけ Shift-JIS にする。隣り合う文字列は、つなげる
//   - 'ab' は 0x6162（前の文字が上）。1文字のときだけ、char の符号に合わせて広げる。全角の文字は、2文字と数える
//   - 整数の定数は、int に入れば int、入らなければ unsigned int（long は int と同じ大きさのため）
//   - 0b0101 の形の、2進数の定数を使える（fxcc の拡張。SDK のヘッダが使っている）
//   - 実数の定数は、いつも float
//   - # 行番号 "ファイル名" は、場所を変えるだけで、トークンにはしない
//   - #pragma の行と、#asm 〜 #endasm は、1つのトークンにする。#asm の中は、UTF-8 のまま渡す
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_C_CLEXER_H__
#define	__C62DEV_C_CLEXER_H__

#include <string>
#include <vector>
#include "message.h"

namespace c62dev {
namespace c {

enum CTokenKind {
	CTOK_END = 0,
	CTOK_NAME,			// 予約語も
	CTOK_INT,
	CTOK_UINT,
	CTOK_FLOAT,
	CTOK_STRING,
	CTOK_PUNCT,
	CTOK_ASM,			// text は #asm の中の行
	CTOK_PRAGMA			// text は #pragma の後ろ
};

struct CTOKEN {
	CTokenKind	kind;
	std::string	text;		// 文字列なら、Shift-JIS の中身（終わりの 0 は入っていない）
	u32			value;
	float		number;
	u32			file;		// ファイルの名前の番号
	u32			line;
};

// 文を、トークンの並びにする。最後は、必ず CTOK_END。files には、出てきたファイルの名前が入る
void tokenize(const std::string *source, bool unsignedChar, MessageList *messages, std::vector<CTOKEN> *out, std::vector<std::string> *files);

}	// c
}	// c62dev

#endif	// __C62DEV_C_CLEXER_H__
