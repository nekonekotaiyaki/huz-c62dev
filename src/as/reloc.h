//--------------------------------------------------------------------------------------------------
// File		: reloc.h
// Desc		: リロケーション（.o のコマンドデータ）を作る。形式は lib/hufile/hufile.h の説明
//--------------------------------------------------------------------------------------------------
#ifndef	__C62DEV_AS_RELOC_H__
#define	__C62DEV_AS_RELOC_H__

#include <vector>
#include "common/types.h"
#include "expr.h"

namespace c62dev {
namespace as {

class RelocWriter {
public:
	RelocWriter();
	virtual ~RelocWriter();

	void clear();

	// 1件足す。pos は書き換える場所（増えていく順）、kind は書き込み方（HUREL_KIND_*）。
	// value が数なら、絶対番地への分岐（jr $8000 など）。外部シンボルには、.o の番号を入れておく
	void add(u32 pos, u32 kind, const ASVALUE *value);

	// 終端を付けたコマンドデータ
	std::vector<u8> finish() const;

private:
	void Advance(u32 pos);
	void Put8(u32 v);
	void Put16(u32 v);
	void Put32(u32 v);
	void PutReference(u32 kind, u8 seg, u32 value);

	std::vector<u8>	mData;
	u32				mPos;		// 最後の記録の位置
};

}	// as
}	// c62dev

#endif	// __C62DEV_AS_RELOC_H__
