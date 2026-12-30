//--------------------------------------------------------------------------------------------------
// File		: toolhome.cpp
// Desc		: 配ったフォルダーの場所
//--------------------------------------------------------------------------------------------------
#include "lib/toolhome/toolhome.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#define	PATH_SIZE	(4096)

namespace c62dev {
namespace toolhome {

static std::string sFixed;		// set で決めた場所

//--------------------------------------------------------------------------------------------------
// FindHome
// Desc		: 今動いている実行ファイルの、2つ上の場所を調べる
// Param	: なし
// Return	: 場所。分からなければ空
//--------------------------------------------------------------------------------------------------
static std::string FindHome(void)
{
#ifdef _WIN32
	// Shift-JIS には、2バイト目が \ と同じ文字があるので、UTF-16 のまま区切ってから、変換する 
	wchar_t wide[PATH_SIZE];
	DWORD length = GetModuleFileNameW(nullptr, wide, PATH_SIZE);
	if ((length == 0) || (length >= PATH_SIZE)) {
		return ("");
	}
	std::wstring path(wide, length);
	for (int i = 0; i < 2; i++) {
		size_t end = path.find_last_of(L"/\\");
		if (end == std::wstring::npos) {
			return ("");
		}
		path.resize(end);
	}
	char text[PATH_SIZE * 2];
	int size = WideCharToMultiByte(CP_ACP, 0, path.c_str(), (int)path.size(), text, sizeof(text), nullptr, nullptr);
	return (std::string(text, (size > 0) ? (size_t)size : 0));
#else
	char text[PATH_SIZE];
	ssize_t size = readlink("/proc/self/exe", text, sizeof(text));
	std::string path(text, (size > 0) ? (size_t)size : 0);
	for (int i = 0; i < 2; i++) {
		size_t end = path.rfind('/');
		if (end == std::string::npos) {
			return ("");
		}
		path.resize(end);
	}
	return (path);
#endif
}
//--------------------------------------------------------------------------------------------------
// folder
// Desc		: 配ったフォルダーの、中のフォルダーの場所を返す。あるかどうかは調べない
// Param	: 中のフォルダーの名前（"include"、"lib"）
// Return	: 場所。分からなければ空
//--------------------------------------------------------------------------------------------------
std::string folder(const char *name)
{
	std::string home = sFixed.empty() ? FindHome() : sFixed;
	return (home.empty() ? "" : home + "/" + name);
}
//--------------------------------------------------------------------------------------------------
// set
// Desc		: 配ったフォルダーの場所を、決めてしまう
// Param	: 場所。nullptr なら、元に戻す
// Return	: なし
//--------------------------------------------------------------------------------------------------
void set(const char *path)
{
	sFixed = (path == nullptr) ? "" : path;
}

}	// toolhome
}	// c62dev
