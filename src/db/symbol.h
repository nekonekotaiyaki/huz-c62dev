//--------------------------------------------------------------------------------------------------
// File		: symbol.h
// Desc		: シンボルの表。.ex かシンボルファイル（リンカーの -y の出力）から作る
//
// 出典: .ex の形は hufile.h、シンボルファイルの形は mapfile.h の説明
// 【CAUTION】
//   - 使うのは公開シンボルだけ。デバッグ情報（ソースの行、ローカル変数）は、まだ読まない
//   - シンボルファイルの gp 相対のシンボル（near 変数）は、値が gp との差なので、アドレスにならない
//     （.ex から読めば、正しいアドレスになる）
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_DB_SYMBOL_H__
#define	__C62DEV_DB_SYMBOL_H__

#include "common/types.h"
#include "lib/hufile/hufile.h"
#include <map>
#include <string>
#include <vector>

namespace c62dev {
namespace db {

class SymbolTable {
public:
	SymbolTable();
	virtual ~SymbolTable();

	// 今の中身を捨てて、読み込む
	void load(const hufile::HUFILE *ex);

	// シンボルファイルを読む。形がおかしければ false（今の中身は、そのまま）
	bool loadSymbolFile(const std::vector<u8> *data);

	bool isEmpty() const;
	bool find(const std::string &name, u32 *address) const;

	// その番地の名前。同じ番地にいくつもあれば、リンカーが作ったもの（_S、_E で始まる）ではないほう。なければ false
	bool findName(u32 address, std::string *name) const;

	// 名前 → アドレス。名前順
	const std::map<std::string, u32> *symbols() const;

private:
	void MakeNames();

	std::map<std::string, u32>	mSymbols;
	std::map<u32, std::string>	mNames;			// アドレス → 名前
};

// ワイルドカードに合うか。* は何文字でも、? は1文字、[x..y] は x から y までの1文字
bool matchWildcard(const char *pattern, const char *name);

// シンボルファイルか（先頭の識別子を見る）
bool isSymbolFile(const std::vector<u8> *data);

}	// db
}	// c62dev

#endif	// __C62DEV_DB_SYMBOL_H__
