//--------------------------------------------------------------------------------------------------
// File		: sjis.h
// Desc		: Shift-JIS（CP932）の文字を、UTF-8 に変換する
//
// プログラムは、1文字を2回に分けて送ることがある（pio_putchar）。1バイト目だけ届いたら、覚えておいて、次に続ける
// 【CAUTION】
//   - 変換の表は、OS のものを使う（Windows は MultiByteToWideChar、ほかは iconv）。OS によって、「～」「－」などの、
//     ごく一部の記号が、違う文字になることがある
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_SJIS_H__
#define	__C62DEV_DB_SJIS_H__

#include "common/types.h"
#include <string>

namespace c62dev {
namespace db {

class SjisDecoder {
public:
	SjisDecoder();
	virtual ~SjisDecoder();

	// 続きを変換する。変換できないバイトは U+FFFD にする
	std::string convert(const std::string &text);

	// 覚えている1バイト目があれば、U+FFFD にして返す。なければ空
	std::string flush();

private:
	u8	mLead;		// まだ組になっていない1バイト目。なければ 0
};

}	// db
}	// c62dev

#endif	// __C62DEV_DB_SJIS_H__
