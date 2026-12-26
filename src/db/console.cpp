//--------------------------------------------------------------------------------------------------
// File		: console.cpp
// Desc		: UTF-8 の文字列を、画面かファイルに出す
//--------------------------------------------------------------------------------------------------
#include "console.h"
#if defined(_WIN32)
#include <io.h>
#include <windows.h>

#define	CONSOLE_CHUNK	(4096)		// 1回に書く文字数
#endif

namespace c62dev {
namespace db {

#if defined(_WIN32)
//--------------------------------------------------------------------------------------------------
// WriteConsoleText
// Desc		: コンソールに書く。改行は CR LF にする
// Param	: コンソール
//			: UTF-8 の文字列
// Return	: なし
//--------------------------------------------------------------------------------------------------
static void WriteConsoleText(HANDLE handle, const std::string &text)
{
	std::string crlf;
	for (char c : text) {
		if (c == '\n') {
			crlf += '\r';
		}
		crlf += c;
	}
	int size = MultiByteToWideChar(CP_UTF8, 0, crlf.data(), (int)crlf.size(), nullptr, 0);
	if (size <= 0) {
		return;
	}
	std::wstring wide((size_t)size, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, crlf.data(), (int)crlf.size(), &wide[0], size);

	// 一度に書ける量に限りがあるので、書けた分だけ進める 
	const wchar_t *p = wide.data();
	DWORD rest = (DWORD)size;
	while (rest != 0) {
		DWORD n = (rest > CONSOLE_CHUNK) ? CONSOLE_CHUNK : rest;
		DWORD done = 0;
		if (!WriteConsoleW(handle, p, n, &done, nullptr) || (done == 0)) {
			return;
		}
		p += done;
		rest -= done;
	}
}
#endif
//--------------------------------------------------------------------------------------------------
// printUtf8
// Desc		: UTF-8 の文字列を出す
// Param	: 出力先
//			: 文字列
// Return	: なし
//--------------------------------------------------------------------------------------------------
void printUtf8(FILE *fp, const std::string &text)
{
#if defined(_WIN32)
	DWORD mode;
	HANDLE handle = (HANDLE)_get_osfhandle(_fileno(fp));
	if ((handle != INVALID_HANDLE_VALUE) && GetConsoleMode(handle, &mode)) {
		fflush(fp);
		WriteConsoleText(handle, text);
		return;
	}
#endif
	fwrite(text.data(), 1, text.size(), fp);
	fflush(fp);
}

}	// db
}	// c62dev
