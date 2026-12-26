//--------------------------------------------------------------------------------------------------
// File		: sjisenc.cpp
// Desc		: UTF-8 の文字列を、Shift-JIS（CP932）に変換する
//--------------------------------------------------------------------------------------------------
#include "sjisenc.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <iconv.h>
#endif

#define	SJIS_CODEPAGE		(932)

namespace c62dev {
namespace sjis {

//--------------------------------------------------------------------------------------------------
// DecodeUtf8
// Desc		: UTF-8 の1文字を読む
// Param	: 文字列
//			: 位置（読んだ分だけ進める）
//			: 文字番号の格納先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool DecodeUtf8(const std::string *text, size_t *pos, u32 *code)
{
	static const u32 MinCode[4] = { 0, 0x80, 0x800, 0x10000 };
	u8 c = (u8)(*text)[*pos];
	u32 more;
	if (c < 0x80) {
		more = 0;
		*code = c;
	}
	else if ((c & 0xE0) == 0xC0) {
		more = 1;
		*code = c & 0x1F;
	}
	else if ((c & 0xF0) == 0xE0) {
		more = 2;
		*code = c & 0x0F;
	}
	else if ((c & 0xF8) == 0xF0) {
		more = 3;
		*code = c & 0x07;
	}
	else {
		return (false);
	}
	if ((text->size() - *pos) <= more) {
		return (false);
	}
	for (u32 i = 1; i <= more; i++) {
		u8 t = (u8)(*text)[*pos + i];
		if ((t & 0xC0) != 0x80) {
			return (false);
		}
		*code = (*code << 6) | (t & 0x3F);
	}
	if ((*code < MinCode[more]) || (*code > 0x10FFFF) || ((*code >= 0xD800) && (*code <= 0xDFFF))) {
		return (false);
	}
	*pos += more + 1;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// EncodeChar
// Desc		: 1文字（ASCII 以外）を変換して、out の後ろに足す
// Param	: 文字番号
//			: 出力先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
static bool EncodeChar(u32 code, std::string *out)
{
	// CP932 の表にない側の文字番号を、ある側に直す 
	switch (code) {
	case 0x301C:	code = 0xFF5E;	break;	// 〜 
	case 0x2212:	code = 0xFF0D;	break;	// − 
	case 0x2016:	code = 0x2225;	break;	// ‖ 
	case 0x2014:	code = 0x2015;	break;	// — 
	}
	if (code > 0xFFFF) {
		return (false);
	}
#if defined(_WIN32)
	wchar_t w = (wchar_t)code;
	char buf[4];
	BOOL lost = FALSE;
	int n = WideCharToMultiByte(SJIS_CODEPAGE, WC_NO_BEST_FIT_CHARS, &w, 1, buf, sizeof(buf), nullptr, &lost);
	if ((n <= 0) || lost) {
		return (false);
	}
	out->append(buf, (size_t)n);
#else
	iconv_t cd = iconv_open("CP932", "UTF-16BE");
	if (cd == (iconv_t)-1) {
		return (false);
	}
	char src[2] = { (char)(code >> 8), (char)code };
	char buf[8];
	char *s = src;
	char *d = buf;
	size_t sn = sizeof(src);
	size_t dn = sizeof(buf);
	size_t r = iconv(cd, &s, &sn, &d, &dn);
	iconv_close(cd);
	if ((r != 0) || (sn != 0)) {
		return (false);
	}
	out->append(buf, sizeof(buf) - dn);
#endif
	return (true);
}
//--------------------------------------------------------------------------------------------------
// appendFromUtf8
// Desc		: UTF-8 の文字列を変換して、out の後ろに足す
// Param	: 文字列
//			: 出力先
// Return	: 成功なら true
//--------------------------------------------------------------------------------------------------
bool appendFromUtf8(const std::string *text, std::string *out)
{
	size_t pos = 0;
	while (pos < text->size()) {
		u32 code;
		if (!DecodeUtf8(text, &pos, &code)) {
			return (false);
		}
		if (code < 0x80) {
			out->push_back((char)code);
		}
		else if (!EncodeChar(code, out)) {
			return (false);
		}
	}
	return (true);
}
//--------------------------------------------------------------------------------------------------
// isUtf8
// Desc		: 正しい UTF-8 か
// Param	: 文字列
// Return	: そうなら true
//--------------------------------------------------------------------------------------------------
bool isUtf8(const std::string *text)
{
	size_t pos = 0;
	while (pos < text->size()) {
		u32 code;
		if (!DecodeUtf8(text, &pos, &code)) {
			return (false);
		}
	}
	return (true);
}

}	// sjis
}	// c62dev
