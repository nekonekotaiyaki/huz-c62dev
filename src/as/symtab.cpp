//--------------------------------------------------------------------------------------------------
// File		: symtab.cpp
// Desc		: シンボルの表
//--------------------------------------------------------------------------------------------------
#include "symtab.h"
#include <algorithm>

#define	SYMHASH_START		(2)
#define	SYMHASH_MULTIPLY	(8164)
#define	SYMHASH_SIZE		(2000)

namespace c62dev {
namespace as {

//--------------------------------------------------------------------------------------------------
// symbolHash
// Desc		: 公開シンボルの並びを決める番号
// Param	: 名前
// Return	: 番号
//--------------------------------------------------------------------------------------------------
u32 symbolHash(const std::string *name)
{
	u32 h = SYMHASH_START;
	for (size_t i = 0; i < name->size(); i++) {
		h = (h * SYMHASH_MULTIPLY + (u8)(*name)[i]) & 0xFFFF;
	}
	return (h % SYMHASH_SIZE);
}
//--------------------------------------------------------------------------------------------------
// SymbolTable
// Desc		: コンストラクタ
//--------------------------------------------------------------------------------------------------
SymbolTable::SymbolTable()
{
}
//--------------------------------------------------------------------------------------------------
// ~SymbolTable
// Desc		: デストラクタ
//--------------------------------------------------------------------------------------------------
SymbolTable::~SymbolTable()
{
}
//--------------------------------------------------------------------------------------------------
// clear
// Desc		: 空にする
//--------------------------------------------------------------------------------------------------
void SymbolTable::clear()
{
	mSymbols.clear();
	mIndex.clear();
}
//--------------------------------------------------------------------------------------------------
// get
// Desc		: 名前で探す。なければ作る
// Param	: 名前
// Return	: シンボル（次に get を呼ぶまで有効）
//--------------------------------------------------------------------------------------------------
ASSYMBOL *SymbolTable::get(const std::string *name)
{
	std::map<std::string, size_t>::const_iterator it = mIndex.find(*name);
	if (it != mIndex.end()) {
		return (&mSymbols[it->second]);
	}
	ASSYMBOL s;
	s.name = *name;
	s.kind = ASSYM_NONE;
	s.type = ASTYPE_ABS;
	s.seg = 0;
	s.value = 0;
	s.isPublic = false;
	s.isExtern = false;
	s.baseReg = -1;
	s.frameReg = -1;
	s.isAddress = false;
	s.ready = false;
	s.externNo = 0;
	mIndex[*name] = mSymbols.size();
	mSymbols.push_back(s);
	return (&mSymbols.back());
}
//--------------------------------------------------------------------------------------------------
// beginPass
// Desc		: パスの始め
//--------------------------------------------------------------------------------------------------
void SymbolTable::beginPass()
{
	for (size_t i = 0; i < mSymbols.size(); i++) {
		mSymbols[i].ready = false;
	}
}
//--------------------------------------------------------------------------------------------------
// publics
// Desc		: 公開シンボルを、.o に書く順に並べる
// Param	: 公開していないラベルも入れるなら true（@ で始まるものと、数の名前は入れない）
// Return	: 公開シンボル（この表を変えるまで有効）
//--------------------------------------------------------------------------------------------------
std::vector<const ASSYMBOL *> SymbolTable::publics(bool locals) const
{
	// 後から入ったものを先に並べてから、番号の順にする（同じ番号の中の順番は、変わらない）
	std::vector<const ASSYMBOL *> list;
	for (size_t i = mSymbols.size(); i > 0; i--) {
		const ASSYMBOL *s = &mSymbols[i - 1];
		bool local = locals && (s->kind == ASSYM_LABEL) && (s->type == ASTYPE_REL) && (s->name[0] != '@');
		if ((s->isPublic || local) && (s->kind != ASSYM_NONE) && (s->kind != ASSYM_TEXT)) {
			list.push_back(s);
		}
	}
	std::stable_sort(list.begin(), list.end(), [](const ASSYMBOL *a, const ASSYMBOL *b) {
		return (symbolHash(&a->name) < symbolHash(&b->name));
	});
	return (list);
}

}	// as
}	// c62dev
