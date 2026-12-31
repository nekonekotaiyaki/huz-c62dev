//--------------------------------------------------------------------------------------------------
// File		: symbol.cpp
// Desc		: シンボルの表
//--------------------------------------------------------------------------------------------------
#include "symbol.h"
#include <string.h>

#define	SYMFILE_ID			"HU01SYM\x1A"
#define	SYMFILE_ID_SIZE		(8)
#define	SYMFILE_HEADER_SIZE	(16)
#define	SYMFILE_ITEM_MIN	(5)			// 値（4バイト）と属性（1バイト）

namespace c62dev {
namespace db {

//--------------------------------------------------------------------------------------------------
// matchWildcard
// Desc		: 名前が、ワイルドカードに合うか
// Param	: ワイルドカード
//			: 名前
// Return	: 合えば true
//--------------------------------------------------------------------------------------------------
bool matchWildcard(const char *pattern, const char *name)
{
	for (; *pattern != '\0'; pattern++, name++) {
		if (*pattern == '*') {
			while (*pattern == '*') {
				pattern++;
			}
			if (*pattern == '\0') {
				return (true);
			}
			for (; *name != '\0'; name++) {
				if (matchWildcard(pattern, name)) {
					return (true);
				}
			}
			return (false);
		}
		if (*name == '\0') {
			return (false);
		}
		const char *end = (*pattern == '[') ? strchr(pattern, ']') : nullptr;
		if (end != nullptr) {
			bool hit = false;
			const char *p = pattern + 1;
			while (p < end) {
				if ((end - p >= 4) && (p[1] == '.') && (p[2] == '.')) {
					hit = hit || ((*name >= p[0]) && (*name <= p[3]));
					p += 4;
				}
				else {
					hit = hit || (*name == *p);
					p++;
				}
			}
			if (!hit) {
				return (false);
			}
			pattern = end;
		}
		else if ((*pattern != '?') && (*pattern != *name)) {
			return (false);
		}
	}
	return (*name == '\0');
}
//--------------------------------------------------------------------------------------------------
// isSymbolFile
// Desc		: シンボルファイルか
// Param	: ファイルの内容
// Return	: シンボルファイルなら true
//--------------------------------------------------------------------------------------------------
bool isSymbolFile(const std::vector<u8> *data)
{
	return ((data->size() >= SYMFILE_HEADER_SIZE) && (memcmp(data->data(), SYMFILE_ID, SYMFILE_ID_SIZE) == 0));
}
//--------------------------------------------------------------------------------------------------
// SymbolTable
// Desc		: コンストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
SymbolTable::SymbolTable()
{
}
//--------------------------------------------------------------------------------------------------
// ~SymbolTable
// Desc		: デストラクタ
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
SymbolTable::~SymbolTable()
{
}
//--------------------------------------------------------------------------------------------------
// load
// Desc		: .ex の公開シンボルを読み込む
// Param	: .ex
// Return	: なし
//--------------------------------------------------------------------------------------------------
void SymbolTable::load(const hufile::HUFILE *ex)
{
	mSymbols.clear();
	for (const auto &s : ex->publics) {
		u32 address;
		switch (s.attr) {
		case HUSYM_ATTR_WIDE:	address = s.value;					break;
		case HUSYM_ATTR_GP:		address = s.address;				break;
		default:				address = HUSYM_EXE_ADDR(s.value);	break;
		}
		mSymbols[s.name] = address;
	}
	MakeNames();
}
//--------------------------------------------------------------------------------------------------
// loadSymbolFile
// Desc		: シンボルファイルを読み込む
// Param	: ファイルの内容
// Return	: 成功なら true。形がおかしければ false で、今の中身は変えない
//--------------------------------------------------------------------------------------------------
bool SymbolTable::loadSymbolFile(const std::vector<u8> *data)
{
	if (!isSymbolFile(data)) {
		return (false);
	}
	std::map<std::string, u32> symbols;
	size_t pos = SYMFILE_HEADER_SIZE;
	for (;;) {
		if (pos >= data->size()) {
			return (false);			// 終わりの 0 がない 
		}
		u32 size = (*data)[pos++];
		if (size == 0) {
			break;
		}
		if ((size < SYMFILE_ITEM_MIN) || (data->size() - pos < size)) {
			return (false);
		}
		const u8 *p = data->data() + pos;
		u32 value = (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
		symbols[std::string((const char *)p + SYMFILE_ITEM_MIN, size - SYMFILE_ITEM_MIN)] = value;
		pos += size;
	}
	mSymbols.swap(symbols);
	MakeNames();
	return (true);
}
//--------------------------------------------------------------------------------------------------
// isEmpty
// Desc		: シンボルが1つもないか
// Param	: なし
// Return	: なければ true
//--------------------------------------------------------------------------------------------------
bool SymbolTable::isEmpty() const
{
	return (mSymbols.empty());
}
//--------------------------------------------------------------------------------------------------
// find
// Desc		: シンボルのアドレスを調べる
// Param	: 名前
//			: 格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool SymbolTable::find(const std::string &name, u32 *address) const
{
	auto it = mSymbols.find(name);
	if (it == mSymbols.end()) {
		return (false);
	}
	*address = it->second;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// findName
// Desc		: その番地の名前を調べる
// Param	: アドレス
//			: 格納先
// Return	: あれば true
//--------------------------------------------------------------------------------------------------
bool SymbolTable::findName(u32 address, std::string *name) const
{
	auto it = mNames.find(address);
	if (it == mNames.end()) {
		return (false);
	}
	*name = it->second;
	return (true);
}
//--------------------------------------------------------------------------------------------------
// symbols
// Desc		: 全部のシンボル
// Param	: なし
// Return	: 名前とアドレスの表
//--------------------------------------------------------------------------------------------------
const std::map<std::string, u32> *SymbolTable::symbols() const
{
	return (&mSymbols);
}
//--------------------------------------------------------------------------------------------------
// private
//--------------------------------------------------------------------------------------------------
// MakeNames
// Desc		: アドレスから名前を引く表を作る。リンカーが作った名前（_S、_E で始まる）は、ほかになければ使う
// Param	: なし
// Return	: なし
//--------------------------------------------------------------------------------------------------
void SymbolTable::MakeNames()
{
	mNames.clear();
	for (int i = 0; i < 2; i++) {
		// 先に入れたほうが残る
		for (const auto &s : mSymbols) {
			bool isLinker = (s.first.compare(0, 2, "_S") == 0) || (s.first.compare(0, 2, "_E") == 0);
			if (isLinker == (i != 0)) {
				mNames.insert(std::make_pair(s.second, s.first));
			}
		}
	}
}

}	// db
}	// c62dev
