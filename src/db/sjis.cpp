//--------------------------------------------------------------------------------------------------
// File		: sjis.cpp
// Desc		: Shift-JIS（CP932）の文字を、UTF-8 に変換する
//--------------------------------------------------------------------------------------------------
#include "sjis.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <iconv.h>
#endif

#define	SJIS_CODEPAGE		(932)
#define	SJIS_REPLACEMENT	"\xEF\xBF\xBD"		// U+FFFD

namespace c62dev {
namespace db {

//--------------------------------------------------------------------------------------------------
// IsLead
// Desc		: 2バイト文字の、1バイト目か
// Param	: バイト
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
static bool IsLead(u8 c)
{
	return (((c >= 0x81) && (c <= 0x9F)) || ((c >= 0xE0) && (c <= 0xFC)));
}
//--------------------------------------------------------------------------------------------------
// IsTrail
// Desc		: 2バイト文字の、2バイト目になれるか
// Param	: バイト
// Return	: なれるなら true
//--------------------------------------------------------------------------------------------------
static bool IsTrail(u8 c)
{
	return ((c >= 0x40) && (c <= 0xFC) && (c != 0x7F));
}
//--------------------------------------------------------------------------------------------------
// ConvertChar
// Desc		: 1文字を変換する
// Param	: 文字（1バイトか2バイト）
//			: バイト数
// Return	: UTF-8 の文字。変換できなければ U+FFFD
//--------------------------------------------------------------------------------------------------
static std::string ConvertChar(const char *src, u32 size)
{
	char out[8];
#if defined(_WIN32)
	wchar_t w[2];
	int n = MultiByteToWideChar(SJIS_CODEPAGE, MB_ERR_INVALID_CHARS, src, (int)size, w, 2);
	if (n <= 0) {
		return (SJIS_REPLACEMENT);
	}
	n = WideCharToMultiByte(CP_UTF8, 0, w, n, out, (int)sizeof(out), nullptr, nullptr);
	if (n <= 0) {
		return (SJIS_REPLACEMENT);
	}
	return (std::string(out, (size_t)n));
#else
	iconv_t cd = iconv_open("UTF-8", "CP932");
	if (cd == (iconv_t)-1) {
		return (SJIS_REPLACEMENT);
	}
	char *in = const_cast<char *>(src);
	size_t inRest = size;
	char *dst = out;
	size_t outRest = sizeof(out);
	size_t r = iconv(cd, &in, &inRest, &dst, &outRest);
	iconv_close(cd);
	if ((r == (size_t)-1) || (inRest != 0)) {
		return (SJIS_REPLACEMENT);
	}
	return (std::string(out, sizeof(out) - outRest));
#endif
}
//--------------------------------------------------------------------------------------------------
// SjisDecoder
// Desc		: コンストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
SjisDecoder::SjisDecoder()
{
	mLead = 0;
}
//--------------------------------------------------------------------------------------------------
// ~SjisDecoder
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
SjisDecoder::~SjisDecoder()
{
}
//--------------------------------------------------------------------------------------------------
// convert
// Desc		: 続きを変換する
// Param	: Shift-JIS の文字列。文字の途中で終わっていてもよい
// Return	: UTF-8 の文字列
//--------------------------------------------------------------------------------------------------
std::string SjisDecoder::convert(const std::string &text)
{
	std::string out;
	for (size_t i = 0; i < text.size(); i++) {
		u8 c = (u8)text[i];
		if (mLead != 0) {
			if (IsTrail(c)) {
				char pair[2] = { (char)mLead, (char)c };
				out += ConvertChar(pair, 2);
				mLead = 0;
				continue;
			}
			// 組にならない。このバイトは、次の文字として見る 
			out += flush();
		}
		if (c < 0x80) {
			out += (char)c;
		}
		else if (IsLead(c)) {
			mLead = c;
		}
		else {
			out += ConvertChar(&text[i], 1);
		}
	}
	return (out);
}
//--------------------------------------------------------------------------------------------------
// flush
// Desc		: 覚えている1バイト目を、捨てる
// Param	: なし
// Return	: あれば U+FFFD、なければ空
//--------------------------------------------------------------------------------------------------
std::string SjisDecoder::flush()
{
	if (mLead == 0) {
		return ("");
	}
	mLead = 0;
	return (SJIS_REPLACEMENT);
}

}	// db
}	// c62dev
