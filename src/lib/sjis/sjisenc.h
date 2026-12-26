//--------------------------------------------------------------------------------------------------
// File		: sjisenc.h
// Desc		: UTF-8 の文字列を、Shift-JIS（CP932）に変換する
//
// ソースは UTF-8、プログラムの中の文字列は Shift-JIS（ROM のフォントが Shift-JIS のため）。
// 変換は、文字列を字句解析するところで、一度だけ使う
// 【CAUTION】
//   - 変換の表は、OS のものを使う（Windows は WideCharToMultiByte、ほかは iconv）
//   - 「〜」「−」「‖」「—」は、OS や入力方法によって別の文字番号になる。どちらで書いても、同じ Shift-JIS の文字にする
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_SJISENC_H__
#define	__C62DEV_SJISENC_H__

#include "common/types.h"
#include <string>

namespace c62dev {
namespace sjis {

// UTF-8 の文字列を変換して、out の後ろに足す。UTF-8 でないバイトか、Shift-JIS にない文字があれば false
bool appendFromUtf8(const std::string *text, std::string *out);

// 正しい UTF-8 か
bool isUtf8(const std::string *text);

}	// sjis
}	// c62dev

#endif	// __C62DEV_SJISENC_H__
